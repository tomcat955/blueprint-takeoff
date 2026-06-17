# ModelerIntegration Module

This module provides a **safe integration point** for an external parametric modeling program (`modeler.exe`) without coupling codebases or risking regressions.

## Architecture

- **No embedded CAD/modeling code** - The modeler is treated as an external CLI executable
- **File-based communication only** - No shared libraries or direct API calls
- **Revision-scoped outputs** - Each job revision generates outputs in isolated directories

## Contract

### Input: buildspec.json

The quoting app writes `buildspec.json` with the following schema:

```json
{
  "schemaVersion": "1.0.0",
  "jobId": "<job identifier>",
  "revision": <integer>,
  "units": "in",
  "items": [
    {
      "type": "handrail",
      "lengthIn": 120.0,
      "heightIn": 42.0
    }
  ]
}
```

### Execution

The quoting app runs:
```
modeler.exe build --in "<path to buildspec.json>" --out "<path to artifacts_tmp>"
```

### Outputs

The modeler writes to `artifacts_tmp/`:
- `cutlist.csv` - Material cutlist
- `parts.dxf` - DXF drawing file
- `report.json` - Execution report (optional)

On success, files are moved from `artifacts_tmp/` to `artifacts/`.

### File Structure

For each job + revision:
```
<projectDataRoot>/jobs/<jobId>/rev-<revision>/
├── buildspec.json
├── modeler.log
└── artifacts/
    ├── cutlist.csv
    ├── parts.dxf
    └── report.json
```

## Usage

1. **From UI**: Tools → Generate DXF + Cutlist
2. **Programmatically**: Use `BuildSpec`, `ModelerRunner`, and `ModelerArtifacts` classes

## Components

### BuildSpec

Generates `buildspec.json` from project data:
- `BuildSpec::generate(project, jobId, revision, outputDir)` - Extract items from project
- `BuildSpec::generate(jobId, revision, items, outputDir)` - Use explicit items
- `BuildSpec::extractHandrailItems(project)` - Extract handrail items from takeoff

### ModelerRunner

Executes `modeler.exe` and captures results:
- `ModelerRunner::run(exePath, buildspecPath, artifactsTmpPath, logPath)` - Run modeler
- `ModelerRunner::findModelerExe()` - Locate modeler.exe in common paths
- Returns `RunResult` with success status, exit code, log path, and error message

### ModelerArtifacts

Manages output files:
- `ModelerArtifacts::findArtifacts(artifactsDir)` - Find output files
- `ModelerArtifacts::promoteArtifacts(artifactsTmpDir, artifactsDir)` - Move from tmp to final
- `ModelerArtifacts::validateArtifacts(artifactsDir, ...)` - Verify required files exist

## Testing

Run tests with:
```cpp
#include "ModelerIntegrationTests.cpp"
ModelerIntegrationTests::runAllTests();
```

Or integrate into your test framework.

## Error Handling

- **Missing modeler.exe**: User-friendly error with PATH search suggestions
- **Process failure**: Error dialog with link to `modeler.log`
- **Missing artifacts**: Validation before promotion, clear error messages
- **File I/O errors**: All operations check return values and report errors

## Future Enhancements

- Store revision counter in project database
- Support additional item types beyond handrails
- Batch processing for multiple revisions
- Progress callbacks for long-running operations

