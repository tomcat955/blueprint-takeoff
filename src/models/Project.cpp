#include "Project.h"

const QString Project::FILE_EXTENSION = ".takeoff.db";
const QString Project::FILE_FILTER = "Takeoff Project (*.takeoff.db);;All Files (*)";

Project::Project()
    : m_db(std::make_unique<ProjectDatabase>())
{
}

Project::~Project()
{
    close();
}

// ============================================================================
// Project File Operations
// ============================================================================

bool Project::create(const QString& filePath)
{
    close();

    if (!m_db->create(filePath)) {
        m_lastError = m_db->lastError();
        return false;
    }

    QMutexLocker locker(&m_dataMutex);
    m_pages.clear();
    m_takeoffItems.clear();
    m_assemblies.clear();
    return true;
}

bool Project::open(const QString& filePath)
{
    close();

    if (!m_db->open(filePath)) {
        m_lastError = m_db->lastError();
        return false;
    }

    reloadPages();
    reloadTakeoffItems();
    reloadAssemblies();
    return true;
}

void Project::close()
{
    QMutexLocker locker(&m_dataMutex);
    if (m_db->isOpen()) {
        m_db->close();
    }
    m_pages.clear();
    m_takeoffItems.clear();
    m_assemblies.clear();
}

bool Project::isOpen() const
{
    return m_db->isOpen();
}

QString Project::filePath() const
{
    return m_db->filePath();
}

// ============================================================================
// Project Settings
// ============================================================================

QString Project::name() const
{
    return m_db->getProjectName();
}

void Project::setName(const QString& name)
{
    m_db->setProjectName(name);
}

double Project::materialPricePerLb() const
{
    return m_db->getMaterialPricePerLb();
}

void Project::setMaterialPricePerLb(double pricePerLb)
{
    m_db->setMaterialPricePerLb(pricePerLb);
}

// ============================================================================
// Pages
// ============================================================================

const QVector<Page>& Project::pages() const
{
    return m_pages;
}

void Project::addPage(const Page& page)
{
    if (m_db->insertPage(page)) {
        m_pages.append(page);
    } else {
        m_lastError = m_db->lastError();
    }
}

void Project::removePage(const QString& pageId)
{
    QMutexLocker locker(&m_dataMutex);
    if (m_db->deletePage(pageId)) {
        // Remove from in-memory cache
        for (int i = m_pages.size() - 1; i >= 0; --i) {
            if (m_pages[i].id() == pageId) {
                m_pages.removeAt(i);
                break;
            }
        }
        // Remove associated items from cache
        for (int i = m_takeoffItems.size() - 1; i >= 0; --i) {
            if (m_takeoffItems[i].pageId() == pageId) {
                m_takeoffItems.removeAt(i);
            }
        }
    } else {
        m_lastError = m_db->lastError();
    }
}

void Project::updatePage(const Page& page)
{
    if (m_db->updatePage(page)) {
        // Update in-memory cache
        for (int i = 0; i < m_pages.size(); ++i) {
            if (m_pages[i].id() == page.id()) {
                m_pages[i] = page;
                break;
            }
        }
    } else {
        m_lastError = m_db->lastError();
    }
}

Page* Project::findPage(const QString& pageId)
{
    for (int i = 0; i < m_pages.size(); ++i) {
        if (m_pages[i].id() == pageId) {
            return &m_pages[i];
        }
    }
    return nullptr;
}

const Page* Project::findPage(const QString& pageId) const
{
    for (int i = 0; i < m_pages.size(); ++i) {
        if (m_pages[i].id() == pageId) {
            return &m_pages[i];
        }
    }
    return nullptr;
}

Page* Project::pageAt(int index)
{
    if (index >= 0 && index < m_pages.size()) {
        return &m_pages[index];
    }
    return nullptr;
}

const Page* Project::pageAt(int index) const
{
    if (index >= 0 && index < m_pages.size()) {
        return &m_pages[index];
    }
    return nullptr;
}

int Project::pageIndex(const QString& pageId) const
{
    for (int i = 0; i < m_pages.size(); ++i) {
        if (m_pages[i].id() == pageId) {
            return i;
        }
    }
    return -1;
}

void Project::reloadPages()
{
    m_pages = m_db->getAllPages();
}

// ============================================================================
// Takeoff Items
// ============================================================================

QVector<TakeoffItem> Project::takeoffItems() const
{
    QMutexLocker locker(&m_dataMutex);
    return m_takeoffItems;  // Return copy for thread safety
}

QVector<TakeoffItem> Project::takeoffItemsForPage(const QString& pageId) const
{
    QMutexLocker locker(&m_dataMutex);
    QVector<TakeoffItem> result;
    for (const TakeoffItem& item : m_takeoffItems) {
        if (item.pageId() == pageId) {
            result.append(item);
        }
    }
    return result;
}

int Project::addTakeoffItem(TakeoffItem& item)
{
    QMutexLocker locker(&m_dataMutex);
    int newId = m_db->insertTakeoffItem(item);
    if (newId > 0) {
        item.setId(newId);
        m_takeoffItems.append(item);
        return newId;
    }
    m_lastError = m_db->lastError();
    return -1;
}

void Project::updateTakeoffItem(const TakeoffItem& item)
{
    QMutexLocker locker(&m_dataMutex);
    if (m_db->updateTakeoffItem(item)) {
        // Update in-memory cache
        for (int i = 0; i < m_takeoffItems.size(); ++i) {
            if (m_takeoffItems[i].id() == item.id()) {
                m_takeoffItems[i] = item;
                break;
            }
        }
    } else {
        m_lastError = m_db->lastError();
    }
}

void Project::removeTakeoffItem(int id)
{
    QMutexLocker locker(&m_dataMutex);
    if (m_db->deleteTakeoffItem(id)) {
        for (int i = m_takeoffItems.size() - 1; i >= 0; --i) {
            if (m_takeoffItems[i].id() == id) {
                m_takeoffItems.removeAt(i);
                break;
            }
        }
    } else {
        m_lastError = m_db->lastError();
    }
}

TakeoffItem* Project::findTakeoffItem(int id)
{
    QMutexLocker locker(&m_dataMutex);
    for (int i = 0; i < m_takeoffItems.size(); ++i) {
        if (m_takeoffItems[i].id() == id) {
            return &m_takeoffItems[i];
        }
    }
    return nullptr;
}

const TakeoffItem* Project::findTakeoffItem(int id) const
{
    QMutexLocker locker(&m_dataMutex);
    for (int i = 0; i < m_takeoffItems.size(); ++i) {
        if (m_takeoffItems[i].id() == id) {
            return &m_takeoffItems[i];
        }
    }
    return nullptr;
}

void Project::reloadTakeoffItems()
{
    QMutexLocker locker(&m_dataMutex);
    m_takeoffItems = m_db->getAllTakeoffItems();
}

// ============================================================================
// Assemblies
// ============================================================================

QVector<Assembly> Project::assemblies() const
{
    QMutexLocker locker(&m_dataMutex);
    return m_assemblies;
}

int Project::addAssembly(Assembly& a)
{
    QMutexLocker locker(&m_dataMutex);
    int newId = m_db->insertAssembly(a);
    if (newId > 0) {
        a.setId(newId);
        m_assemblies.append(a);
        return newId;
    }
    m_lastError = m_db->lastError();
    return -1;
}

void Project::updateAssembly(const Assembly& a)
{
    QMutexLocker locker(&m_dataMutex);
    if (m_db->updateAssembly(a)) {
        for (int i = 0; i < m_assemblies.size(); ++i) {
            if (m_assemblies[i].id() == a.id()) {
                m_assemblies[i] = a;
                break;
            }
        }
    } else {
        m_lastError = m_db->lastError();
    }
}

void Project::removeAssembly(int assemblyId, bool deleteChildren)
{
    QMutexLocker locker(&m_dataMutex);
    if (deleteChildren) {
        QVector<int> childIds;
        for (const TakeoffItem& it : m_takeoffItems) {
            if (it.assemblyId() == assemblyId) childIds.append(it.id());
        }
        for (int id : childIds) {
            m_db->deleteTakeoffItem(id);
            for (int i = m_takeoffItems.size() - 1; i >= 0; --i) {
                if (m_takeoffItems[i].id() == id) {
                    m_takeoffItems.removeAt(i);
                    break;
                }
            }
        }
    } else {
        m_db->detachItemsFromAssembly(assemblyId);
        for (TakeoffItem& it : m_takeoffItems) {
            if (it.assemblyId() == assemblyId) it.setAssemblyId(0);
        }
    }
    m_db->deleteAssembly(assemblyId);
    for (int i = m_assemblies.size() - 1; i >= 0; --i) {
        if (m_assemblies[i].id() == assemblyId) {
            m_assemblies.removeAt(i);
            break;
        }
    }
}

Assembly* Project::findAssembly(int id)
{
    QMutexLocker locker(&m_dataMutex);
    for (Assembly& a : m_assemblies) {
        if (a.id() == id) return &a;
    }
    return nullptr;
}

const Assembly* Project::findAssembly(int id) const
{
    QMutexLocker locker(&m_dataMutex);
    for (const Assembly& a : m_assemblies) {
        if (a.id() == id) return &a;
    }
    return nullptr;
}

QVector<TakeoffItem> Project::takeoffItemsForAssembly(int assemblyId) const
{
    QMutexLocker locker(&m_dataMutex);
    QVector<TakeoffItem> out;
    for (const TakeoffItem& it : m_takeoffItems) {
        if (it.assemblyId() == assemblyId) out.append(it);
    }
    return out;
}

QString Project::suggestMarkForName(const QString& name) const
{
    QMutexLocker locker(&m_dataMutex);
    if (name.isEmpty()) return QString();
    const QString prefix = name + "-";
    int highest = 0;
    for (const Assembly& a : m_assemblies) {
        const QString m = a.mark();
        if (!m.startsWith(prefix)) continue;
        const QString tail = m.mid(prefix.size());
        bool ok = false;
        const int n = tail.toInt(&ok);
        if (ok && n > highest) highest = n;
    }
    return QString("%1-%2").arg(name).arg(highest + 1);
}

void Project::reloadAssemblies()
{
    QMutexLocker locker(&m_dataMutex);
    m_assemblies = m_db->getAllAssemblies();
}

// ============================================================================
// Shapes
// ============================================================================

bool Project::hasShapes() const
{
    return m_db->hasShapes();
}

int Project::shapeCount() const
{
    return m_db->getShapeCount();
}

QStringList Project::allDesignations() const
{
    return m_db->getAllDesignations();
}

QStringList Project::linearDesignations() const
{
    QStringList out;
    for (const ProjectDatabase::Shape& s : m_db->getAllShapes()) {
        if (s.shapeType != QStringLiteral("MESH") && s.shapeType != QStringLiteral("PLATE")
            && s.shapeType != QStringLiteral("COUNT")) {
            out.append(s.designation);
        }
    }
    return out;
}

QStringList Project::areaDesignations() const
{
    QStringList out;
    for (const ProjectDatabase::Shape& s : m_db->getAllShapes()) {
        if (s.shapeType == QStringLiteral("MESH") || s.shapeType == QStringLiteral("PLATE")) {
            out.append(s.designation);
        }
    }
    return out;
}

QStringList Project::countDesignations() const
{
    QStringList out;
    for (const ProjectDatabase::Shape& s : m_db->getAllShapes()) {
        if (s.shapeType == QStringLiteral("COUNT")) {
            out.append(s.designation);
        }
    }
    return out;
}

QStringList Project::shapeTypes() const
{
    return m_db->getShapeTypes();
}

QVector<ProjectDatabase::Shape> Project::searchShapes(const QString& text,
                                                       const QString& typeFilter,
                                                       int limit) const
{
    return m_db->searchShapes(text, typeFilter, limit);
}

ProjectDatabase::Shape Project::getShape(int shapeId) const
{
    // Note: getShape() only reads from database, but we protect it for consistency
    // and to prevent any potential issues if database access is not fully thread-safe
    QMutexLocker locker(&m_dataMutex);
    return m_db->getShape(shapeId);
}

ProjectDatabase::Shape Project::getShapeByDesignation(const QString& designation) const
{
    QMutexLocker locker(&m_dataMutex);
    return m_db->getShapeByDesignation(designation);
}

// ============================================================================
// Thread-Safe Snapshot for Quote Summary
// ============================================================================

Project::QuoteSummarySnapshot Project::snapshotForQuoteSummary() const
{
    QuoteSummarySnapshot snapshot;
    
    QMutexLocker locker(&m_dataMutex);
    
    snapshot.isOpen = m_db->isOpen();
    if (!snapshot.isOpen) {
        return snapshot;  // Return empty snapshot if project not open
    }
    
    // Deep copy of all takeoff items (already returns copy, but we're under lock)
    snapshot.items = m_takeoffItems;
    
    // Build shape weight map (value types only)
    // We need to query shapes for each unique shapeId in items
    QSet<int> uniqueShapeIds;
    for (const TakeoffItem& item : snapshot.items) {
        if (item.shapeId() > 0) {
            uniqueShapeIds.insert(item.shapeId());
        }
    }
    
    // Query shapes (database access is thread-safe, but we're already under lock)
    for (int shapeId : uniqueShapeIds) {
        try {
            ProjectDatabase::Shape shape = m_db->getShape(shapeId);
            snapshot.shapeWeights.insert(shapeId, shape.wLbPerFt);
            snapshot.shapeRatesSqft.insert(shapeId, shape.ratePerSqft);
            snapshot.shapeTypes.insert(shapeId, shape.shapeType);
        } catch (...) {
            snapshot.shapeWeights.insert(shapeId, 0.0);
            snapshot.shapeRatesSqft.insert(shapeId, 0.0);
        }
    }
    
    // Lock released here (locker destructor)
    return snapshot;
}

int Project::importShapesFromCsv(const QString& csvPath)
{
    return m_db->importShapesFromCsv(csvPath);
}

// ============================================================================
// Error Handling
// ============================================================================

QString Project::lastError() const
{
    return m_lastError;
}
