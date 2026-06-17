// Quick test program to reproduce the crash: new project + add PDF
#include <QApplication>
#include <QDebug>
#include <QThread>
#include "MainWindow.h"
#include "PdfBackend.h"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    
    qDebug() << "[TEST] Starting new project + PDF test...";
    
    QString pdfPath = "C:\\Users\\User\\quoting\\T25-115-MILLER FINAL 12.3.25 (1).pdf";
    if (argc > 1) {
        pdfPath = QString::fromLocal8Bit(argv[1]);
    }
    
    qDebug() << "[TEST] PDF path:" << pdfPath;
    
    // Create main window
    MainWindow window;
    window.show();
    
    // Process events to let window initialize
    QApplication::processEvents();
    QThread::msleep(1000);
    QApplication::processEvents();
    
    qDebug() << "[TEST] Window shown, creating project...";
    
    // Create a new project (simulate File > New Project)
    QString dbPath = "C:\\Users\\User\\quoting\\build\\test_crash_new_project.takeoff.db";
    QFile::remove(dbPath);  // Clean start
    
    // Use the project's create method directly
    if (!window.m_project.create(dbPath)) {
        qCritical() << "[TEST] FAILED to create project:" << window.m_project.lastError();
        return 1;
    }
    
    qDebug() << "[TEST] Project created, initializing UI...";
    
    // Initialize UI components (what onNewProject does)
    window.m_addImagePageAction->setEnabled(true);
    window.m_addPdfAction->setEnabled(true);
    window.m_importShapesAction->setEnabled(true);
    
    // Set database on docks
    window.m_textSearchDock->setDatabase(window.m_project.database());
    window.m_bookmarksPanel->setDatabase(window.m_project.database());
    window.m_tradeLensDock->setDatabase(window.m_project.database());
    
    QApplication::processEvents();
    QThread::msleep(500);
    
    qDebug() << "[TEST] Project initialized, loading PDF...";
    
    // Now load PDF (simulate Add PDF workflow)
    if (!window.loadPdfForTest(pdfPath)) {
        qCritical() << "[TEST] FAILED to load PDF";
        return 1;
    }
    
    qDebug() << "[TEST] PDF loaded, waiting for processing...";
    
    // Wait for text extraction and preloading to complete
    for (int i = 0; i < 30; ++i) {
        QApplication::processEvents();
        QThread::msleep(500);
        
        // Check if window is still alive
        if (!window.isVisible()) {
            qCritical() << "[TEST] Window disappeared - CRASH DETECTED!";
            return 1;
        }
    }
    
    qDebug() << "[TEST] Test completed successfully!";
    
    // Keep window open for a bit to see if it crashes later
    QThread::msleep(2000);
    QApplication::processEvents();
    
    return 0;
}




