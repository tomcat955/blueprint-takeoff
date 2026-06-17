# Crash Prevention Checklist

This document outlines the patterns and practices to follow when developing the Blueprint Takeoff application to prevent crashes and maintain stability.

## Quick Reference Checklist

Before committing code, verify:

- [ ] No raw pointers stored in containers (use `QPointer` for QObject-derived items)
- [ ] All background thread signals use `Qt::QueuedConnection`
- [ ] Scene item access checks `isItemValid()` first
- [ ] Operations check `m_opState.canModifyScene()` before modifying scene
- [ ] Container access has bounds checking
- [ ] Critical paths have `Q_ASSERT` for invariants
- [ ] Exception handlers reset state flags

---

## 1. Scene Item Ownership

### The Problem
QGraphicsScene owns items added to it. If you store pointers to these items elsewhere (e.g., in a `QMap` or `QVector`), those pointers become dangling when:
- `scene->clear()` is called
- The item is explicitly deleted
- The item is removed from the scene

### The Solution

**For QObject-derived items (e.g., `TextAnnotationItem`):**
```cpp
// GOOD: QPointer auto-nulls when item is deleted
QMap<int, QPointer<TextAnnotationItem>> m_items;

// Access safely:
if (auto item = m_items.value(id)) {
    item->doSomething();  // Only if still valid
}
```

**For non-QObject items (e.g., `QGraphicsRectItem`):**
```cpp
// Clear tracking containers BEFORE calling scene->clear()
m_textHighlightRects.clear();
m_measurementGraphics.clear();
m_scene->clear();
```

**Use the safe access API:**
```cpp
// Check validity before access
if (isItemValid(item)) {
    item->setRect(...);
}

// Use safeRemoveItem() instead of scene->removeItem()
safeRemoveItem(item);

// Use safeDeleteItem() to remove, delete, and null in one call
safeDeleteItem(item);  // item is now nullptr
```

---

## 2. Threading and Signals

### The Problem
Qt signals emitted from background threads (e.g., `QtConcurrent::run`) are delivered via `DirectConnection` by default, causing the slot to run in the worker thread. This leads to crashes when the slot accesses UI objects.

### The Solution

**Always specify `Qt::QueuedConnection` for cross-thread signals:**
```cpp
connect(m_engine, &Engine::completed,
        this, &MainWindow::onCompleted, Qt::QueuedConnection);
```

**For signals emitted from `QtConcurrent::run`:**
```cpp
QtConcurrent::run([this]() {
    // Do work...
    
    // Use invokeMethod for safe cross-thread calls
    QMetaObject::invokeMethod(this, "onCompleted", Qt::QueuedConnection,
                              Q_ARG(int, result));
});
```

---

## 3. Page Switch Coordination

### The Problem
Operations like highlighting or zooming may be triggered while a page switch is in progress. This causes crashes because:
- The scene is being modified (items added/removed)
- The view is being reset
- Pointers to old scene items are invalid

### The Solution

**Check operation state before modifying the scene:**
```cpp
void MyClass::applyHighlight(const QRectF& rect)
{
    // Block if page switch in progress
    if (m_opState.isBusy()) {
        qDebug() << "Highlight blocked - operation in progress:" 
                 << m_opState.currentOperation;
        return;
    }
    
    // Safe to proceed
    m_blueprintView->setHighlight(rect);
}
```

**Use the deferred pattern for cross-page operations:**
```cpp
// If navigating to a different page, defer the highlight
if (needPageSwitch) {
    m_deferredHighlightBbox = bbox;
    m_deferredHighlightTimer->start(100);  // Retry after page loads
} else {
    applyHighlightNow(bbox);
}
```

---

## 4. Defensive Programming Patterns

### Bounds Checking
```cpp
// GOOD: Check before access
if (index >= 0 && index < m_items.size()) {
    return m_items[index];
}
return nullptr;

// GOOD: Use .value() with default for QMap
return m_map.value(key, defaultValue);
```

### Null Checks
```cpp
// GOOD: Check pointer before use
if (m_blueprintView && m_blueprintView->scene()) {
    m_blueprintView->scene()->addItem(item);
}

// GOOD: Use QPointer for widgets that may be deleted
QPointer<QDialog> dialog = new QDialog(this);
dialog->exec();
if (dialog) {  // Check if still valid
    // dialog was not deleted
}
```

### Assertions for Invariants
```cpp
// GOOD: Assert preconditions in debug builds
void MyClass::processPage(Page* page)
{
    Q_ASSERT(page && "Page must not be null");
    Q_ASSERT(m_scene && "Scene must exist");
    Q_ASSERT(m_opState.canModifyScene() && "Cannot modify scene now");
    
    // ... implementation
}
```

---

## 5. Exception Safety

### Reset State on Exceptions
```cpp
void MainWindow::loadPage()
{
    m_opState.pageLoadInProgress = true;
    m_opState.currentOperation = "Loading page";
    
    try {
        doExpensiveLoad();
        m_opState.pageLoadInProgress = false;
        m_opState.currentOperation.clear();
    } catch (const std::exception& e) {
        // CRITICAL: Reset state even on failure
        m_opState.pageLoadInProgress = false;
        m_opState.currentOperation.clear();
        qWarning() << "Load failed:" << e.what();
    } catch (...) {
        m_opState.pageLoadInProgress = false;
        m_opState.currentOperation.clear();
        qWarning() << "Unknown exception in loadPage";
    }
}
```

---

## 6. Debug Tools

### Enable Sanitizers (Development)
```bash
# Configure with sanitizers
cmake -DENABLE_SANITIZERS=ON ..
cmake --build .
```

### Crash Logging
The application automatically logs crash information to:
- `%APPDATA%/BlueprintTakeoff/logs/crash.log`
- `%APPDATA%/BlueprintTakeoff/dumps/crash_*.dmp`

Use `CrashHandler::setLastAction()` to record the current operation:
```cpp
void MainWindow::doRiskyOperation()
{
    CrashHandler::setLastAction("MainWindow::doRiskyOperation - starting");
    // ... do work
    CrashHandler::setLastAction("MainWindow::doRiskyOperation - complete");
}
```

---

## 7. Code Review Checklist

When reviewing code, check for:

1. **Raw pointers in containers**: Replace with `QPointer` or ID-based lookup
2. **Missing connection type**: Add `Qt::QueuedConnection` for thread-crossing signals
3. **Missing state checks**: Add `m_opState` checks before scene modifications
4. **Missing bounds checks**: Add validation before container access
5. **Missing null checks**: Validate pointers before dereferencing
6. **State not reset on error**: Ensure exception handlers reset flags
7. **Scene modification during iteration**: Copy containers before modifying

---

## Summary of Safe Patterns

| Pattern | Use Case |
|---------|----------|
| `QPointer<T>` | Store references to QObject-derived items |
| `Qt::QueuedConnection` | Connect signals from background threads |
| `m_opState.isBusy()` | Check before starting async operations |
| `m_opState.canModifyScene()` | Check before modifying scene |
| `isItemValid(item)` | Validate item before access |
| `safeRemoveItem(item)` | Remove item from scene safely |
| `safeDeleteItem(item)` | Remove, delete, and null pointer |
| `Q_ASSERT(condition)` | Assert invariants in debug builds |
| `CrashHandler::setLastAction()` | Log current operation for debugging |











