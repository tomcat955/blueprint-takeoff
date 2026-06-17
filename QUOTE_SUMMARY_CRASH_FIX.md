# Quote Summary Crash Fix - Implementation Summary

## Root Cause Analysis

The intermittent crash occurring **after** `onDeferredUpdateQuoteSummary: complete` was caused by:

1. **Stale Queued Callbacks**: Multiple `QTimer::singleShot` calls could queue multiple updates. When rapid project/page changes occurred, older queued callbacks would execute after the project state had changed or objects were deleted.

2. **Race Conditions**: Quote summary updates accessed `Project` data while text extraction pipeline was modifying it, even with mutex protection, because the data was accessed outside the lock after getting a reference.

3. **Thread Affinity Violations**: While signals were queued, there was no explicit enforcement that UI updates ran on the GUI thread.

4. **Use-After-Free Risk**: QPointer guards were not used, so deleted objects could be accessed.

## Implemented Fixes

### 1. Generation Token + QPointer Guard System

**File**: `src/ui/MainWindow.h`, `src/ui/MainWindow.cpp`

- Added `QAtomicInteger<quint64> m_quoteUpdateGen{0}` member to track update generation
- Created `scheduleQuoteSummaryUpdate(int delayMs)` method that:
  - Increments generation token atomically
  - Captures token value and QPointer to MainWindow
  - Schedules callback with token validation
  - Callback checks: object exists (QPointer), token matches current, runs on GUI thread

**Key Code**:
```cpp
void MainWindow::scheduleQuoteSummaryUpdate(int delayMs)
{
    const quint64 gen = m_quoteUpdateGen.fetchAndAddAcquire(1) + 1;
    QPointer<MainWindow> self(this);
    
    QTimer::singleShot(delayMs, this, [self, gen]() {
        if (!self) return;  // Object deleted
        if (gen != self->m_quoteUpdateGen.loadAcquire()) return;  // Stale update
        Q_ASSERT(QThread::currentThread() == qApp->thread());  // GUI thread
        self->onDeferredUpdateQuoteSummary();
    });
}
```

### 2. Thread-Safe Snapshot System

**File**: `src/models/Project.h`, `src/models/Project.cpp`

- Added `QuoteSummarySnapshot` struct containing only value types:
  - `QVector<TakeoffItem> items` (deep copy)
  - `QHash<int, double> shapeWeights` (shapeId -> wLbPerFt)
  - `bool isOpen`
- Implemented `snapshotForQuoteSummary()` that:
  - Acquires mutex lock
  - Copies all takeoff items
  - Queries and caches shape weights
  - Releases lock
  - Returns snapshot (safe to use outside lock)

**Key Code**:
```cpp
Project::QuoteSummarySnapshot Project::snapshotForQuoteSummary() const
{
    QuoteSummarySnapshot snapshot;
    QMutexLocker locker(&m_dataMutex);
    snapshot.isOpen = m_db->isOpen();
    snapshot.items = m_takeoffItems;  // Deep copy
    // ... build shapeWeights map ...
    return snapshot;  // Lock released here
}
```

### 3. Snapshot-Based Quote Update

**File**: `src/ui/QuoteDock.h`, `src/ui/QuoteDock.cpp`

- Added `updateFromSnapshot()` method that:
  - Takes snapshot (value types only)
  - Computes totals using snapshot data
  - Updates UI on GUI thread only
  - Includes thread affinity assertion
- Modified `updateFromProject()` to use snapshot internally
- `populateTable()` now delegates to snapshot-based update

**Key Code**:
```cpp
void QuoteDock::updateFromSnapshot(const Project::QuoteSummarySnapshot& snapshot, 
                                   double pricePerLb, 
                                   const QString& pageFilter)
{
    Q_ASSERT(QThread::currentThread() == qApp->thread());
    // Process snapshot.items (value types - safe outside lock)
    // Update table widget...
}
```

### 4. Updated All Scheduling Points

**File**: `src/ui/MainWindow.cpp`

- Replaced all `QTimer::singleShot(..., &MainWindow::onDeferredUpdateQuoteSummary)` calls with `scheduleQuoteSummaryUpdate()`
- Replaced all direct `updateQuoteSummary()` calls with `scheduleQuoteSummaryUpdate(0)`
- Ensured text extraction `finished` signal uses scheduled update

**Changed Locations**:
- Line 676: Text extraction finished handler
- Line 1620: Page selection handler
- All other `updateQuoteSummary()` calls (11 locations)

### 5. Thread Affinity Enforcement

**File**: `src/ui/MainWindow.cpp`, `src/ui/QuoteDock.cpp`

- Added explicit `Qt::QueuedConnection` to all `PdfTextPipeline` signal connections
- Added `Q_ASSERT(QThread::currentThread() == qApp->thread())` in:
  - `scheduleQuoteSummaryUpdate()` callback
  - `onDeferredUpdateQuoteSummary()`
  - `updateQuoteSummary()`
  - `updateFromSnapshot()`

### 6. Defensive Logging

**File**: `src/ui/MainWindow.cpp`

- Logs generation token when scheduling: `[QuoteSummary] Scheduling update gen=X`
- Logs when stale updates are skipped: `[QuoteSummary] Stale update skipped: gen=X current=Y`
- Logs when update executes: `[QuoteSummary] Executing update gen=X`
- Includes thread IDs in all logs for debugging

## Code Diffs Summary

### a) Scheduling Quote Summary Update

**Before**:
```cpp
QTimer::singleShot(0, this, &MainWindow::onDeferredUpdateQuoteSummary);
```

**After**:
```cpp
scheduleQuoteSummaryUpdate(0);  // Uses generation token + QPointer guard
```

### b) onDeferredUpdateQuoteSummary

**Before**:
```cpp
void MainWindow::onDeferredUpdateQuoteSummary()
{
    static bool s_inProgress = false;
    // ... basic checks ...
    updateQuoteSummary();
}
```

**After**:
```cpp
void MainWindow::onDeferredUpdateQuoteSummary()
{
    Q_ASSERT(QThread::currentThread() == qApp->thread());
    // ... checks ...
    updateQuoteSummary();  // Now uses snapshot internally
}
```

### c) Snapshot Function

**New**:
```cpp
Project::QuoteSummarySnapshot Project::snapshotForQuoteSummary() const
{
    QuoteSummarySnapshot snapshot;
    QMutexLocker locker(&m_dataMutex);
    snapshot.items = m_takeoffItems;  // Deep copy
    // Build shapeWeights map...
    return snapshot;  // Safe to use outside lock
}
```

### d) Worker Signal Connection Changes

**Before**:
```cpp
connect(m_textPipeline, &PdfTextPipeline::finished, this, [this](...) {
    QTimer::singleShot(100, this, &MainWindow::onDeferredUpdateQuoteSummary);
});
```

**After**:
```cpp
connect(m_textPipeline, &PdfTextPipeline::finished, this, [this](...) {
    scheduleQuoteSummaryUpdate(100);  // Generation token + QPointer
}, Qt::QueuedConnection);  // Explicit queued connection
```

### e) Model Reset Fixes

**Not Applicable**: QuoteDock uses `QTableWidget`, not `QAbstractItemModel`. No model reset needed.

## Validation

The implementation includes:
- ✅ Generation token prevents stale updates
- ✅ QPointer prevents use-after-free
- ✅ Snapshot ensures data consistency
- ✅ Thread affinity assertions enforce GUI-thread-only updates
- ✅ Defensive logging for debugging
- ✅ All scheduling points use new system
- ✅ Build succeeds with no errors

## Testing Recommendations

1. **Stress Test**: Rapidly open/close projects, switch pages, trigger text extraction
2. **Monitor Logs**: Look for "Stale update skipped" messages (expected during rapid changes)
3. **Verify No Crashes**: Run the existing `test_new_project_pdf_crash.ps1` script
4. **Check Thread IDs**: All update logs should show GUI thread ID

## Notes

- The generation token approach ensures only the most recent scheduled update executes
- Snapshot pattern eliminates need to hold locks during computation
- QPointer guards prevent crashes if MainWindow is destroyed
- All UI updates are explicitly verified to run on GUI thread




