#!/usr/bin/env python3
"""
Train a small model to rank dimension-to-candidate links.

Usage:
    python train_dimension_linker.py --data training_dimension_linking.jsonl --output dimension_linker

Output:
    - dimension_linker.onnx       : ONNX model for inference
    - dimension_linker_norm.json  : Normalization parameters (mean/std)
    - dimension_linker_metrics.json : Training metrics

The model takes a feature matrix [N, F] and outputs scores [N] for ranking candidates.
"""

import argparse
import json
import sys
from pathlib import Path
from typing import List, Dict, Tuple, Any
import numpy as np

# Feature configuration
FEATURE_NAMES = [
    'distance_center',
    'dx',
    'dy',
    'bbox_overlap',
    'nearest_edge_dist',
    'angle_diff',
    'has_angle_diff',  # Binary flag: 1 if angle_diff was present
]
NUM_FEATURES = len(FEATURE_NAMES)


def load_dataset(jsonl_path: str) -> List[Dict[str, Any]]:
    """Load JSONL dataset."""
    rows = []
    with open(jsonl_path, 'r', encoding='utf-8') as f:
        for line_num, line in enumerate(f, 1):
            line = line.strip()
            if not line:
                continue
            try:
                row = json.loads(line)
                rows.append(row)
            except json.JSONDecodeError as e:
                print(f"Warning: Skipping line {line_num}: {e}", file=sys.stderr)
    return rows


def extract_features(candidate: Dict[str, Any]) -> np.ndarray:
    """Extract feature vector from a candidate."""
    features = candidate.get('features', {})
    
    # Core features
    distance_center = features.get('distance_center', 0.0)
    dx = features.get('dx', 0.0)
    dy = features.get('dy', 0.0)
    bbox_overlap = features.get('bbox_overlap', 0.0)
    nearest_edge_dist = features.get('nearest_edge_dist', 0.0)
    
    # Handle optional angle_diff
    has_angle_diff = 1.0 if 'angle_diff' in features else 0.0
    angle_diff = features.get('angle_diff', 0.0)
    
    return np.array([
        distance_center,
        dx,
        dy,
        bbox_overlap,
        nearest_edge_dist,
        angle_diff,
        has_angle_diff,
    ], dtype=np.float32)


def build_training_data(rows: List[Dict[str, Any]]) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """
    Build training data from dataset rows.
    
    Returns:
        X: Feature matrix [N, F]
        y: Labels [N] (1 for correct candidate, 0 for others)
        sample_weights: [N] weights to balance rows with different candidate counts
    """
    all_features = []
    all_labels = []
    all_weights = []
    
    for row in rows:
        candidates = row.get('candidates', [])
        label = row.get('label', {})
        label_type = label.get('type', '')
        label_id = label.get('id', -1)
        
        if not candidates:
            continue
        
        # Weight each candidate inversely to number of candidates in this row
        # So rows with many candidates don't dominate
        weight = 1.0 / len(candidates)
        
        for cand in candidates:
            feat = extract_features(cand)
            all_features.append(feat)
            
            # Check if this is the labeled candidate
            # Handle both token_id (new schema) and id (old schema)
            cand_id = cand.get('token_id', cand.get('id', -1))
            is_match = (cand.get('type', '') == label_type and cand_id == label_id)
            all_labels.append(1.0 if is_match else 0.0)
            all_weights.append(weight)
    
    X = np.array(all_features, dtype=np.float32)
    y = np.array(all_labels, dtype=np.float32)
    weights = np.array(all_weights, dtype=np.float32)
    
    return X, y, weights


def compute_normalization(X: np.ndarray) -> Tuple[np.ndarray, np.ndarray]:
    """Compute mean and std for feature normalization."""
    mean = np.mean(X, axis=0)
    std = np.std(X, axis=0)
    # Avoid division by zero
    std = np.where(std < 1e-8, 1.0, std)
    return mean, std


def normalize_features(X: np.ndarray, mean: np.ndarray, std: np.ndarray) -> np.ndarray:
    """Apply z-score normalization."""
    return (X - mean) / std


def evaluate_ranking(rows: List[Dict[str, Any]], model, mean: np.ndarray, std: np.ndarray) -> Dict[str, float]:
    """Evaluate model ranking performance."""
    top1_correct = 0
    top3_correct = 0
    total = 0
    
    for row in rows:
        candidates = row.get('candidates', [])
        label = row.get('label', {})
        label_type = label.get('type', '')
        label_id = label.get('id', -1)
        
        if not candidates:
            continue
        
        # Build feature matrix for this row's candidates
        X_row = np.array([extract_features(c) for c in candidates], dtype=np.float32)
        X_norm = normalize_features(X_row, mean, std)
        
        # Get model scores
        scores = model.predict_proba(X_norm)[:, 1] if hasattr(model, 'predict_proba') else model.predict(X_norm)
        
        # Rank by score (descending)
        ranked_indices = np.argsort(-scores)
        
        # Find ground truth index
        gt_idx = -1
        for i, cand in enumerate(candidates):
            cand_id = cand.get('token_id', cand.get('id', -1))
            if cand.get('type', '') == label_type and cand_id == label_id:
                gt_idx = i
                break
        
        if gt_idx < 0:
            continue
        
        total += 1
        
        # Check top-1
        if ranked_indices[0] == gt_idx:
            top1_correct += 1
        
        # Check top-3
        if gt_idx in ranked_indices[:3]:
            top3_correct += 1
    
    return {
        'top1_accuracy': top1_correct / total if total > 0 else 0.0,
        'top3_accuracy': top3_correct / total if total > 0 else 0.0,
        'total_samples': total,
    }


def train_logistic_regression(X: np.ndarray, y: np.ndarray, weights: np.ndarray):
    """Train logistic regression model."""
    from sklearn.linear_model import LogisticRegression
    
    model = LogisticRegression(
        max_iter=1000,
        class_weight='balanced',
        solver='lbfgs',
        random_state=42
    )
    model.fit(X, y, sample_weight=weights)
    return model


def train_mlp(X: np.ndarray, y: np.ndarray, weights: np.ndarray, epochs: int = 100):
    """Train small MLP model using PyTorch."""
    try:
        import torch
        import torch.nn as nn
        import torch.optim as optim
        from torch.utils.data import TensorDataset, DataLoader
    except ImportError:
        print("PyTorch not available, falling back to logistic regression", file=sys.stderr)
        return None
    
    class MLP(nn.Module):
        def __init__(self, input_dim):
            super().__init__()
            self.net = nn.Sequential(
                nn.Linear(input_dim, 32),
                nn.ReLU(),
                nn.Dropout(0.2),
                nn.Linear(32, 16),
                nn.ReLU(),
                nn.Dropout(0.2),
                nn.Linear(16, 1),
                nn.Sigmoid()
            )
        
        def forward(self, x):
            return self.net(x).squeeze(-1)
    
    # Convert to tensors
    X_t = torch.tensor(X, dtype=torch.float32)
    y_t = torch.tensor(y, dtype=torch.float32)
    w_t = torch.tensor(weights, dtype=torch.float32)
    
    model = MLP(X.shape[1])
    optimizer = optim.Adam(model.parameters(), lr=0.001)
    criterion = nn.BCELoss(reduction='none')
    
    dataset = TensorDataset(X_t, y_t, w_t)
    loader = DataLoader(dataset, batch_size=64, shuffle=True)
    
    model.train()
    for epoch in range(epochs):
        total_loss = 0.0
        for batch_X, batch_y, batch_w in loader:
            optimizer.zero_grad()
            pred = model(batch_X)
            loss = (criterion(pred, batch_y) * batch_w).mean()
            loss.backward()
            optimizer.step()
            total_loss += loss.item()
        
        if (epoch + 1) % 20 == 0:
            print(f"Epoch {epoch+1}/{epochs}, Loss: {total_loss:.4f}")
    
    model.eval()
    return model


def export_to_onnx_sklearn(model, output_path: str, num_features: int):
    """Export sklearn model to ONNX."""
    try:
        from skl2onnx import convert_sklearn
        from skl2onnx.common.data_types import FloatTensorType
    except ImportError:
        print("skl2onnx not available. Install with: pip install skl2onnx", file=sys.stderr)
        return False
    
    initial_type = [('features', FloatTensorType([None, num_features]))]
    onnx_model = convert_sklearn(model, initial_types=initial_type)
    
    with open(output_path, 'wb') as f:
        f.write(onnx_model.SerializeToString())
    
    return True


def export_to_onnx_pytorch(model, output_path: str, num_features: int):
    """Export PyTorch model to ONNX."""
    import torch
    
    model.eval()
    dummy_input = torch.randn(1, num_features)
    
    torch.onnx.export(
        model,
        dummy_input,
        output_path,
        input_names=['features'],
        output_names=['scores'],
        dynamic_axes={
            'features': {0: 'batch_size'},
            'scores': {0: 'batch_size'}
        },
        opset_version=11
    )
    return True


def save_normalization(mean: np.ndarray, std: np.ndarray, output_path: str):
    """Save normalization parameters to JSON."""
    data = {
        'feature_names': FEATURE_NAMES,
        'mean': mean.tolist(),
        'std': std.tolist(),
    }
    with open(output_path, 'w') as f:
        json.dump(data, f, indent=2)


def save_model_weights(model, output_path: str):
    """Save logistic regression weights to JSON for lightweight C++ inference."""
    if not hasattr(model, 'coef_'):
        print(f"Warning: Model has no coef_ attribute, skipping weights export", file=sys.stderr)
        return False
    
    data = {
        'model_type': 'logistic',
        'weights': model.coef_[0].tolist(),  # Shape is (1, n_features)
        'bias': float(model.intercept_[0]),
        'feature_names': FEATURE_NAMES,
    }
    with open(output_path, 'w') as f:
        json.dump(data, f, indent=2)
    return True


def main():
    parser = argparse.ArgumentParser(description='Train dimension linker model')
    parser.add_argument('--data', required=True, help='Path to JSONL training data')
    parser.add_argument('--output', default='dimension_linker', help='Output prefix for model files')
    parser.add_argument('--model-type', choices=['logistic', 'mlp'], default='logistic',
                        help='Model type: logistic (default) or mlp')
    parser.add_argument('--epochs', type=int, default=100, help='Training epochs for MLP')
    parser.add_argument('--test-split', type=float, default=0.2, help='Test split ratio')
    args = parser.parse_args()
    
    # Load data
    print(f"Loading dataset from {args.data}...")
    rows = load_dataset(args.data)
    print(f"Loaded {len(rows)} labeled examples")
    
    if len(rows) < 2:
        print("Error: Need at least 2 training examples", file=sys.stderr)
        return 1
    
    # Split train/test
    np.random.seed(42)
    indices = np.random.permutation(len(rows))
    split_idx = int(len(rows) * (1 - args.test_split))
    train_rows = [rows[i] for i in indices[:split_idx]]
    test_rows = [rows[i] for i in indices[split_idx:]]
    
    print(f"Train: {len(train_rows)}, Test: {len(test_rows)}")
    
    # Build training data
    X_train, y_train, weights_train = build_training_data(train_rows)
    print(f"Training data shape: {X_train.shape}")
    print(f"Positive samples: {y_train.sum():.0f} / {len(y_train)}")
    
    # Compute normalization on training data
    mean, std = compute_normalization(X_train)
    X_train_norm = normalize_features(X_train, mean, std)
    
    # Train model
    print(f"\nTraining {args.model_type} model...")
    if args.model_type == 'mlp':
        model = train_mlp(X_train_norm, y_train, weights_train, args.epochs)
        if model is None:
            print("Falling back to logistic regression")
            model = train_logistic_regression(X_train_norm, y_train, weights_train)
            args.model_type = 'logistic'
    else:
        model = train_logistic_regression(X_train_norm, y_train, weights_train)
    
    # Evaluate
    print("\nEvaluating...")
    train_metrics = evaluate_ranking(train_rows, model, mean, std)
    test_metrics = evaluate_ranking(test_rows, model, mean, std)
    
    print(f"\nTrain - Top-1: {train_metrics['top1_accuracy']:.2%}, Top-3: {train_metrics['top3_accuracy']:.2%}")
    print(f"Test  - Top-1: {test_metrics['top1_accuracy']:.2%}, Top-3: {test_metrics['top3_accuracy']:.2%}")
    
    # Export model
    onnx_path = f"{args.output}.onnx"
    weights_path = f"{args.output}_weights.json"
    norm_path = f"{args.output}_norm.json"
    metrics_path = f"{args.output}_metrics.json"
    
    print(f"\nExporting model...")
    
    # Try ONNX export
    if args.model_type == 'mlp':
        success = export_to_onnx_pytorch(model, onnx_path, NUM_FEATURES)
    else:
        success = export_to_onnx_sklearn(model, onnx_path, NUM_FEATURES)
    
    if not success:
        print("Warning: ONNX export failed (skl2onnx may not be installed)", file=sys.stderr)
    else:
        print(f"ONNX model saved to {onnx_path}")
    
    # Export weights JSON for lightweight C++ inference
    if args.model_type == 'logistic':
        if save_model_weights(model, weights_path):
            print(f"Model weights saved to {weights_path}")
    else:
        print("Note: MLP weights JSON export not supported, use ONNX", file=sys.stderr)
    
    # Save normalization
    save_normalization(mean, std, norm_path)
    print(f"Normalization params saved to {norm_path}")
    
    # Save metrics
    all_metrics = {
        'model_type': args.model_type,
        'num_features': NUM_FEATURES,
        'feature_names': FEATURE_NAMES,
        'train': train_metrics,
        'test': test_metrics,
        'num_train_rows': len(train_rows),
        'num_test_rows': len(test_rows),
    }
    with open(metrics_path, 'w') as f:
        json.dump(all_metrics, f, indent=2)
    print(f"Metrics saved to {metrics_path}")
    
    return 0


if __name__ == '__main__':
    sys.exit(main())

