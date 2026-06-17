# Dimension Linker Training Tools

## Overview

This directory contains tools for training ML models to rank dimension-to-candidate links.
Two models are supported:
- **Text Model**: Ranks nearby text tokens as dimension targets
- **Path Model**: Ranks detected line segments as dimension targets

## Files

- `train_dimension_linker.py` - Training script for TEXT candidate model (7 features)
- `train_path_linker.py` - Training script for PATH candidate model (8 features)
- `requirements.txt` - Python dependencies

## Quick Start

### 1. Install Dependencies

```bash
pip install numpy scikit-learn
# For MLP model:
pip install torch
# For ONNX export:
pip install skl2onnx onnx
```

### 2. Generate Training Data

Use the C++ app to label dimension candidates:

```bash
# First, dump the PDF to see tokens and candidates (with paths)
BlueprintTakeoff.exe --dump-text "drawing.pdf" --page 0 --include-path-candidates

# Review dump_text_output.json to find dimension tokens and their candidates
# Then label correct associations:

# For TEXT candidate:
BlueprintTakeoff.exe --label \
    --dump-text "drawing.pdf" \
    --page 0 \
    --dim-id 42 \
    --cand-type text \
    --cand-id 5

# For PATH candidate:
BlueprintTakeoff.exe --label \
    --dump-text "drawing.pdf" \
    --page 0 \
    --dim-id 42 \
    --cand-type path \
    --cand-id 156 \
    --include-path-candidates

# Repeat for multiple examples
# Labels are appended to training_dimension_linking.jsonl
```

### 3. Train Models

```bash
# Train TEXT model (for text candidates)
python train_dimension_linker.py \
    --data training_dimension_linking.jsonl \
    --output dimension_linker \
    --model-type logistic

# Train PATH model (for path candidates)
python train_path_linker.py \
    --data training_dimension_linking.jsonl \
    --output path_linker
```

### 4. Use Trained Models

```bash
# Text-only mode (default):
BlueprintTakeoff.exe --dump-text "drawing.pdf" \
    --rank \
    --text-model dimension_linker_weights.json \
    --text-norm dimension_linker_norm.json

# Path mode (when line segments are the targets):
BlueprintTakeoff.exe --dump-text "drawing.pdf" \
    --include-path-candidates \
    --rank \
    --path-model path_linker_weights.json \
    --path-norm path_linker_norm.json

# Both models (path candidates preferred when available):
BlueprintTakeoff.exe --dump-text "drawing.pdf" \
    --include-path-candidates \
    --rank \
    --text-model dimension_linker_weights.json \
    --text-norm dimension_linker_norm.json \
    --path-model path_linker_weights.json \
    --path-norm path_linker_norm.json

# Verify models with self-test:
BlueprintTakeoff.exe --self-test \
    --model dimension_linker_weights.json \
    --norm dimension_linker_norm.json \
    --path-model path_linker_weights.json \
    --path-norm path_linker_norm.json
```

## Model Scoring Behavior

When `--rank` is enabled, the scoring logic follows these rules:

1. **Path candidates + path model available**: Score ONLY path candidates with path model, set `candidate_pool="path"`
2. **No path model, but text model available**: Score ONLY text candidates with text model, set `candidate_pool="text"`
3. **No models available**: Use heuristic scoring (distance-based), set `source="heuristic"` and `needs_review=true`

Manual overrides (`--apply-labels`) always take precedence with `source="manual"` and `confidence=1.0`.

## Output Files

After training, you'll have:

| File | Description |
|------|-------------|
| `dimension_linker.onnx` | ONNX model for inference |
| `dimension_linker_norm.json` | Feature normalization parameters |
| `dimension_linker_metrics.json` | Training/test metrics |

## Feature Vector

The model uses these features (in order):

| Index | Feature | Description |
|-------|---------|-------------|
| 0 | distance_center | Euclidean distance from dimension to candidate center |
| 1 | dx | Horizontal offset (candidate - dimension) |
| 2 | dy | Vertical offset (candidate - dimension) |
| 3 | bbox_overlap | Intersection area / min(dim area, cand area) |
| 4 | nearest_edge_dist | Distance from dim center to nearest candidate edge |
| 5 | angle_diff | Angle difference in radians (0 if not available) |
| 6 | has_angle_diff | 1.0 if angle_diff was present, 0.0 otherwise |

## Normalization JSON Format

```json
{
  "feature_names": ["distance_center", "dx", "dy", ...],
  "mean": [125.5, 0.0, -10.2, ...],
  "std": [80.3, 45.1, 40.8, ...]
}
```

## Metrics JSON Format

```json
{
  "model_type": "logistic",
  "num_features": 7,
  "feature_names": [...],
  "train": {
    "top1_accuracy": 0.85,
    "top3_accuracy": 0.95,
    "total_samples": 100
  },
  "test": {
    "top1_accuracy": 0.80,
    "top3_accuracy": 0.92,
    "total_samples": 25
  }
}
```

## Tips

1. **Start small**: 20-50 labeled examples is enough to get started
2. **Use logistic regression first**: It's more stable with small datasets
3. **Check metrics**: If top-3 accuracy is high but top-1 is low, the model is learning but needs more data
4. **Review errors**: Look at cases where the model was wrong to understand what features are missing

