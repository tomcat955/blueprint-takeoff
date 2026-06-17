#include "SuperDebugOrchestrator.h"
#include "TestReporter.h"
#include "RaceConditionTester.h"
#include "ChaosStressTester.h"
#include "StaticAnalysisRunner.h"
#include "../ui/MainWindow.h"
#include "../core/CrashHandler.h"
#include "../core/DebugLogger.h"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QDebug>

#include <cstdio>

// ============================================================================
// SuperDebugOrchestrator Implementation
// ============================================================================

SuperDebugOrchestrator::SuperDebugOrchestrator(QObject* parent)
    : QObject(parent)
    , m_totalPassed(0)
    , m_totalFailed(0)
{
}

SuperDebugOrchestrator::~SuperDebugOrchestrator()
{
}

void SuperDebugOrchestrator::initModules()
{
    m_reporter = std::make_unique<TestReporter>();
    m_raceTester = std::make_unique<RaceConditionTester>(m_reporter.get());
    m_stressTester = std::make_unique<ChaosStressTester>(m_reporter.get());
    m_staticRunner = std::make_unique<StaticAnalysisRunner>(m_reporter.get());
}

int SuperDebugOrchestrator::run(const Config& config)
{
    CrashHandler::setLastAction("SuperDebugOrchestrator::run - start");
    
    // Initialize modules
    initModules();
    
    // Set up reporter
    QString jsonPath = QDir(config.outputDir).filePath("super_debug_report.json");
    QString consolePath = QDir(config.outputDir).filePath("super_debug_console.log");
    QString htmlPath = QDir(config.outputDir).filePath("super_debug_dashboard.html");
    
    m_reporter->setOutputPaths(jsonPath, consolePath, htmlPath);
    m_reporter->setVerbose(config.verbose);
    
    // Calculate total expected tests
    int expectedTests = 0;
    if (config.focus == "all" || config.focus == "race") expectedTests += 15;
    if (config.focus == "all" || config.focus == "stress") expectedTests += 10;
    if (config.focus == "all" || config.focus == "static") expectedTests += 5;
    
    // Generate seed if not specified
    int seed = config.seed;
    if (seed == 0) {
        seed = generateSeed();
    }
    
    // Print banner
    printBanner();
    
    // Start test session
    QString sessionName = QString("Super Debug Test - %1")
        .arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss"));
    m_reporter->begin(sessionName, expectedTests);
    
    m_reporter->info("config", QString("PDF: %1").arg(config.pdfPath));
    m_reporter->info("config", QString("Duration: %1s").arg(config.durationSeconds));
    m_reporter->info("config", QString("Seed: %1").arg(seed));
    m_reporter->info("config", QString("Focus: %1").arg(config.focus));
    
    emit testSuiteStarted();
    
    // Create MainWindow for UI tests
    MainWindow* window = nullptr;
    bool needsWindow = (config.focus == "all" || config.focus == "race" || config.focus == "stress");
    
    if (needsWindow && !config.pdfPath.isEmpty()) {
        window = new MainWindow();
        window->show();
        QApplication::processEvents();
    }
    
    // Run selected test categories
    bool success = true;
    
    if (config.focus == "all" || config.focus == "race") {
        emit categoryStarted("race");
        runRaceTests(window, config);
    }
    
    if (config.focus == "all" || config.focus == "stress") {
        emit categoryStarted("stress");
        runStressTests(window, config);
    }
    
    if (config.focus == "all" || config.focus == "static") {
        emit categoryStarted("static");
        runStaticTests(config);
    }
    
    // Cleanup
    if (window) {
        window->close();
        delete window;
    }
    
    // End session
    m_reporter->end();
    
    bool overallPassed = m_reporter->overallPassed();
    emit testSuiteComplete(overallPassed);
    
    return overallPassed ? 0 : 1;
}

void SuperDebugOrchestrator::runRaceTests(MainWindow* window, const Config& config)
{
    CrashHandler::setLastAction("SuperDebugOrchestrator::runRaceTests");
    
    m_reporter->info("race", "");
    m_reporter->info("race", "╔══════════════════════════════════════════════════════════════════════╗");
    m_reporter->info("race", "║                    RACE CONDITION TESTS                              ║");
    m_reporter->info("race", "╚══════════════════════════════════════════════════════════════════════╝");
    
    int seed = config.seed != 0 ? config.seed : generateSeed();
    
    // Connect signals for progress tracking
    connect(m_raceTester.get(), &RaceConditionTester::allTestsComplete,
            this, [this](int passed, int failed) {
        m_totalPassed += passed;
        m_totalFailed += failed;
        emit categoryComplete("race", passed, failed);
    });
    
    m_raceTester->runAllTests(window, config.pdfPath, seed);
}

void SuperDebugOrchestrator::runStressTests(MainWindow* window, const Config& config)
{
    CrashHandler::setLastAction("SuperDebugOrchestrator::runStressTests");
    
    m_reporter->info("stress", "");
    m_reporter->info("stress", "╔══════════════════════════════════════════════════════════════════════╗");
    m_reporter->info("stress", "║                    CHAOS/STRESS TESTS                                ║");
    m_reporter->info("stress", "╚══════════════════════════════════════════════════════════════════════╝");
    
    ChaosStressTester::Config stressConfig;
    stressConfig.durationSeconds = config.durationSeconds;
    stressConfig.seed = config.seed != 0 ? config.seed : generateSeed();
    stressConfig.verbose = config.verbose;
    
    connect(m_stressTester.get(), &ChaosStressTester::allTestsComplete,
            this, [this](int passed, int failed) {
        m_totalPassed += passed;
        m_totalFailed += failed;
        emit categoryComplete("stress", passed, failed);
    });
    
    m_stressTester->runAllTests(window, config.pdfPath, stressConfig);
}

void SuperDebugOrchestrator::runStaticTests(const Config& config)
{
    CrashHandler::setLastAction("SuperDebugOrchestrator::runStaticTests");
    
    m_reporter->info("static", "");
    m_reporter->info("static", "╔══════════════════════════════════════════════════════════════════════╗");
    m_reporter->info("static", "║                    STATIC ANALYSIS                                   ║");
    m_reporter->info("static", "╚══════════════════════════════════════════════════════════════════════╝");
    
    StaticAnalysisRunner::Config staticConfig;
    staticConfig.threadSafetyOnly = false;
    
    connect(m_staticRunner.get(), &StaticAnalysisRunner::analysisComplete,
            this, [this](int total, int critical) {
        int failed = critical;
        int passed = critical == 0 ? 1 : 0;
        m_totalPassed += passed;
        m_totalFailed += failed > 0 ? 1 : 0;
        emit categoryComplete("static", passed, failed > 0 ? 1 : 0);
    });
    
    m_staticRunner->runAnalysis(config.sourceDir, staticConfig);
}

void SuperDebugOrchestrator::printBanner()
{
    const char* banner = R"(
    ╔══════════════════════════════════════════════════════════════════════════════╗
    ║                                                                              ║
    ║   ███████╗██╗   ██╗██████╗ ███████╗██████╗                                   ║
    ║   ██╔════╝██║   ██║██╔══██╗██╔════╝██╔══██╗                                  ║
    ║   ███████╗██║   ██║██████╔╝█████╗  ██████╔╝                                  ║
    ║   ╚════██║██║   ██║██╔═══╝ ██╔══╝  ██╔══██╗                                  ║
    ║   ███████║╚██████╔╝██║     ███████╗██║  ██║                                  ║
    ║   ╚══════╝ ╚═════╝ ╚═╝     ╚══════╝╚═╝  ╚═╝                                  ║
    ║                                                                              ║
    ║   ██████╗ ███████╗██████╗ ██╗   ██╗ ██████╗  ██████╗ ███████╗██████╗         ║
    ║   ██╔══██╗██╔════╝██╔══██╗██║   ██║██╔════╝ ██╔════╝ ██╔════╝██╔══██╗        ║
    ║   ██║  ██║█████╗  ██████╔╝██║   ██║██║  ███╗██║  ███╗█████╗  ██████╔╝        ║
    ║   ██║  ██║██╔══╝  ██╔══██╗██║   ██║██║   ██║██║   ██║██╔══╝  ██╔══██╗        ║
    ║   ██████╔╝███████╗██████╔╝╚██████╔╝╚██████╔╝╚██████╔╝███████╗██║  ██║        ║
    ║   ╚═════╝ ╚══════╝╚═════╝  ╚═════╝  ╚═════╝  ╚═════╝ ╚══════╝╚═╝  ╚═╝        ║
    ║                                                                              ║
    ║          ██████╗  ██████╗  ██████╗  ██████╗                                  ║
    ║         ██╔═══██╗██╔═████╗██╔═████╗██╔═████╗                                 ║
    ║         ╚██████╔╝██║██╔██║██║██╔██║██║██╔██║                                 ║
    ║          ╚═══██║ ████╔╝██║████╔╝██║████╔╝██║                                 ║
    ║          ██████╔╝╚██████╔╝╚██████╔╝╚██████╔╝                                 ║
    ║          ╚═════╝  ╚═════╝  ╚═════╝  ╚═════╝                                  ║
    ║                                                                              ║
    ║               CRASH TEST HANDLER 9000                                        ║
    ║               "It's gonna run the f*** out of your program"                  ║
    ║                                                                              ║
    ╚══════════════════════════════════════════════════════════════════════════════╝
)";
    
    fprintf(stdout, "%s\n", banner);
    fflush(stdout);
}

int SuperDebugOrchestrator::generateSeed() const
{
    return static_cast<int>(QDateTime::currentMSecsSinceEpoch() & 0x7FFFFFFF);
}

bool SuperDebugOrchestrator::parseArgs(const QStringList& args, Config& config)
{
    for (int i = 0; i < args.size(); ++i) {
        const QString& arg = args[i];
        
        if (arg == "--test-duration" && i + 1 < args.size()) {
            config.durationSeconds = args[++i].toInt();
            if (config.durationSeconds <= 0) config.durationSeconds = 60;
        }
        else if (arg == "--seed" && i + 1 < args.size()) {
            config.seed = args[++i].toInt();
        }
        else if (arg == "--skip-static") {
            config.skipStatic = true;
        }
        else if (arg == "--focus" && i + 1 < args.size()) {
            config.focus = args[++i].toLower();
            if (config.focus != "race" && config.focus != "stress" && 
                config.focus != "static" && config.focus != "all") {
                qWarning() << "Invalid focus:" << config.focus << "- using 'all'";
                config.focus = "all";
            }
        }
        else if (arg == "--verbose" || arg == "-v") {
            config.verbose = true;
        }
        else if (arg == "--output-dir" && i + 1 < args.size()) {
            config.outputDir = args[++i];
        }
        else if (arg == "--source-dir" && i + 1 < args.size()) {
            config.sourceDir = args[++i];
        }
        else if (arg == "--help" || arg == "-h") {
            printUsage();
            return false;
        }
        else if (!arg.startsWith("-") && config.pdfPath.isEmpty()) {
            // First non-option argument is the PDF path
            config.pdfPath = arg;
        }
    }
    
    return true;
}

void SuperDebugOrchestrator::printUsage()
{
    const char* usage = R"(
Super Debugger Crash Test Handler 9000

USAGE:
    BlueprintTakeoff.exe --super-debug-test <pdf-path> [options]

ARGUMENTS:
    <pdf-path>              Path to PDF file for testing

OPTIONS:
    --test-duration <sec>   Duration for chaos tests in seconds (default: 60)
    --seed <number>         Random seed for reproducibility (default: time-based)
    --skip-static           Skip static analysis (clang-tidy)
    --focus <category>      Run only specific category:
                              race   - Race condition tests
                              stress - Chaos/stress tests
                              static - Static analysis
                              all    - All tests (default)
    --verbose, -v           Enable verbose output
    --output-dir <path>     Output directory for reports (default: build)
    --source-dir <path>     Source directory for static analysis (default: src)
    --help, -h              Show this help

EXAMPLES:
    BlueprintTakeoff.exe --super-debug-test test.pdf
    BlueprintTakeoff.exe --super-debug-test test.pdf --test-duration 120 --verbose
    BlueprintTakeoff.exe --super-debug-test test.pdf --focus race --seed 12345
    BlueprintTakeoff.exe --super-debug-test --focus static --source-dir src/core

OUTPUT:
    build/super_debug_report.json     Full JSON report
    build/super_debug_console.log     Plain text log
    build/super_debug_dashboard.html  Interactive HTML dashboard

)";
    
    fprintf(stdout, "%s", usage);
    fflush(stdout);
}









