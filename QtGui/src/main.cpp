#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QStandardPaths>

#include <optional>

#include "platform/debuglog.h"
#include "platform/qtplatform.h"
#include "viewmodels/chatviewmodel.h"
#include "viewmodels/commandsviewmodel.h"
#include "viewmodels/geometryviewmodel.h"
#include "viewmodels/settingsviewmodel.h"

// The program was called FEM3D until 2026-12-31: take over the settings from then, once.
static void copyOldSettings()
{
    const QFileInfo settings(QSettings().fileName());
    const QString old = settings.absolutePath() + "/../FEM3D/" + settings.fileName();
    if (!settings.exists() && QFile::exists(old) && QDir().mkpath(settings.absolutePath()))
        QFile::copy(old, settings.absoluteFilePath());
}

// Composition root: the only place that knows both the core and its Qt side.
int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setOrganizationName("FEMi3D");
    QGuiApplication::setApplicationName("Workbench");
    // A file, not the registry: if it cannot be written, the settings still work until the program ends.
    QSettings::setDefaultFormat(QSettings::IniFormat);
    copyOldSettings();
    QQuickStyle::setStyle("Fusion");
    QFont uiFont(QStringLiteral("Segoe UI"));
    uiFont.setPixelSize(13);
    uiFont.setStyleStrategy(QFont::PreferAntialias);
    QGuiApplication::setFont(uiFont);
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);     // OCCT draws the part with OpenGL

    std::optional<DebugLog> log;            // only with --debug
    if (app.arguments().contains("--debug"))
        log.emplace(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/logs");

    QtPlatform platform;
    workbench::SolverClient solver(platform);
    workbench::LlamaServer llama(platform);

    CommandsViewModel commands(solver);
    SettingsViewModel settings(solver, llama);
    ChatViewModel chat(solver, llama);
    GeometryViewModel geometry(solver);
    QObject::connect(&settings, &SettingsViewModel::solverChanged, &commands, &CommandsViewModel::solverChanged);

    int result = 1;
    {
        QQmlApplicationEngine engine;       // destroyed before the objects it shows
        QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                         [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
        engine.setInitialProperties({{"commands", QVariant::fromValue(&commands)},
                                     {"settings", QVariant::fromValue(&settings)},
                                     {"chat", QVariant::fromValue(&chat)},
                                     {"geometry", QVariant::fromValue(&geometry)}});
        engine.loadFromModule("FEM3D.Workbench", "Main");
        settings.startSolver();
        result = app.exec();
    }
    // The view models are destroyed first, so the core must stop calling them.
    llama.m_onStateChanged = nullptr;
    solver.m_callbacks = {};
    solver.stop();
    llama.stop();
    return result;
}
