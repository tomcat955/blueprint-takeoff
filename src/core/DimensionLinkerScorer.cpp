#include "DimensionLinkerScorer.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <cmath>

bool DimensionLinkerScorer::loadNormalization(const QString& normPath)
{
    QFile file(normPath);
    if (!file.open(QIODevice::ReadOnly)) {
        m_lastError = QString("Cannot open normalization file: %1").arg(normPath);
        return false;
    }
    
    QByteArray data = file.readAll();
    file.close();
    
    QJsonParseError parseError;
    QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        m_lastError = QString("JSON parse error in %1: %2").arg(normPath, parseError.errorString());
        return false;
    }
    
    QJsonObject obj = doc.object();
    
    // Load mean
    QJsonArray meanArray = obj["mean"].toArray();
    m_mean.clear();
    m_mean.reserve(meanArray.size());
    for (const QJsonValue& v : meanArray) {
        m_mean.push_back(static_cast<float>(v.toDouble()));
    }
    
    // Load std
    QJsonArray stdArray = obj["std"].toArray();
    m_std.clear();
    m_std.reserve(stdArray.size());
    for (const QJsonValue& v : stdArray) {
        float val = static_cast<float>(v.toDouble());
        // Avoid division by zero
        m_std.push_back(val < 1e-8f ? 1.0f : val);
    }
    
    if (m_mean.size() != m_std.size() || m_mean.empty()) {
        m_lastError = QString("Invalid normalization: mean size=%1, std size=%2")
            .arg(m_mean.size()).arg(m_std.size());
        return false;
    }
    
    m_normLoaded = true;
    return true;
}

bool DimensionLinkerScorer::loadModelWeights(const QString& modelPath)
{
    QFile file(modelPath);
    if (!file.open(QIODevice::ReadOnly)) {
        m_lastError = QString("Cannot open model file: %1").arg(modelPath);
        return false;
    }
    
    QByteArray data = file.readAll();
    file.close();
    
    QJsonParseError parseError;
    QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        m_lastError = QString("JSON parse error in %1: %2").arg(modelPath, parseError.errorString());
        return false;
    }
    
    QJsonObject obj = doc.object();
    
    QString modelType = obj["model_type"].toString();
    if (modelType != "logistic") {
        m_lastError = QString("Unsupported model type: %1 (only 'logistic' supported)").arg(modelType);
        return false;
    }
    
    // Load weights
    QJsonArray weightsArray = obj["weights"].toArray();
    m_weights.clear();
    m_weights.reserve(weightsArray.size());
    for (const QJsonValue& v : weightsArray) {
        m_weights.push_back(static_cast<float>(v.toDouble()));
    }
    
    // Load bias
    m_bias = static_cast<float>(obj["bias"].toDouble());
    
    if (m_weights.empty()) {
        m_lastError = "Model weights array is empty";
        return false;
    }
    
    m_modelLoaded = true;
    return true;
}

double DimensionLinkerScorer::score(const std::vector<float>& features) const
{
    if (!isReady()) {
        return 0.0;
    }
    
    std::vector<float> normFeatures = normalize(features);
    
    // Compute dot product + bias
    double z = m_bias;
    size_t n = std::min(normFeatures.size(), m_weights.size());
    for (size_t i = 0; i < n; ++i) {
        z += normFeatures[i] * m_weights[i];
    }
    
    return sigmoid(z);
}

std::vector<double> DimensionLinkerScorer::scoreBatch(
    const std::vector<std::vector<float>>& featureMatrix) const
{
    std::vector<double> scores;
    scores.reserve(featureMatrix.size());
    
    for (const auto& features : featureMatrix) {
        scores.push_back(score(features));
    }
    
    return scores;
}

std::vector<float> DimensionLinkerScorer::normalize(const std::vector<float>& features) const
{
    std::vector<float> result;
    result.reserve(features.size());
    
    for (size_t i = 0; i < features.size() && i < m_mean.size(); ++i) {
        result.push_back((features[i] - m_mean[i]) / m_std[i]);
    }
    
    // Pad with zeros if features has fewer elements
    while (result.size() < m_mean.size()) {
        result.push_back(0.0f);
    }
    
    return result;
}

double DimensionLinkerScorer::sigmoid(double x)
{
    // Clamp to avoid overflow
    if (x > 20.0) return 1.0;
    if (x < -20.0) return 0.0;
    return 1.0 / (1.0 + std::exp(-x));
}











