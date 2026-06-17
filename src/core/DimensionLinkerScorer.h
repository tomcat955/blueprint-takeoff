#ifndef DIMENSIONLINKERSCORER_H
#define DIMENSIONLINKERSCORER_H

#include <QString>
#include <QVector>
#include <vector>
#include <optional>

/**
 * @brief Simple ML scorer for dimension-candidate ranking.
 * 
 * Loads normalization parameters and model weights from JSON files.
 * Supports logistic regression models exported from sklearn.
 * 
 * For ONNX models, use ONNX Runtime separately. This class provides
 * a lightweight alternative for simple linear models.
 */
class DimensionLinkerScorer {
public:
    DimensionLinkerScorer() = default;
    
    /**
     * @brief Load normalization parameters from JSON file.
     * 
     * Expected format:
     * {
     *   "feature_names": ["distance_center", "dx", ...],
     *   "mean": [125.5, 0.0, ...],
     *   "std": [80.3, 45.1, ...]
     * }
     * 
     * @param normPath Path to normalization JSON file
     * @return true if loaded successfully
     */
    bool loadNormalization(const QString& normPath);
    
    /**
     * @brief Load model weights from JSON file.
     * 
     * Expected format (from sklearn LogisticRegression):
     * {
     *   "model_type": "logistic",
     *   "weights": [0.1, -0.5, ...],  // coef_
     *   "bias": 0.2                   // intercept_
     * }
     * 
     * @param modelPath Path to model weights JSON file
     * @return true if loaded successfully
     */
    bool loadModelWeights(const QString& modelPath);
    
    /**
     * @brief Check if scorer is ready to use.
     */
    bool isReady() const { return m_normLoaded && m_modelLoaded; }
    
    /**
     * @brief Score a single candidate.
     * @param features Raw feature vector (not normalized)
     * @return Probability score [0, 1]
     */
    double score(const std::vector<float>& features) const;
    
    /**
     * @brief Score multiple candidates.
     * @param featureMatrix [N x F] matrix of raw features
     * @return Vector of probability scores [0, 1]
     */
    std::vector<double> scoreBatch(const std::vector<std::vector<float>>& featureMatrix) const;
    
    /**
     * @brief Get the last error message.
     */
    QString lastError() const { return m_lastError; }
    
    /**
     * @brief Get expected number of features.
     */
    int numFeatures() const { return static_cast<int>(m_mean.size()); }

private:
    // Normalization parameters
    std::vector<float> m_mean;
    std::vector<float> m_std;
    bool m_normLoaded = false;
    
    // Model weights (logistic regression)
    std::vector<float> m_weights;
    float m_bias = 0.0f;
    bool m_modelLoaded = false;
    
    QString m_lastError;
    
    /**
     * @brief Normalize a feature vector.
     */
    std::vector<float> normalize(const std::vector<float>& features) const;
    
    /**
     * @brief Apply sigmoid function.
     */
    static double sigmoid(double x);
};

#endif // DIMENSIONLINKERSCORER_H











