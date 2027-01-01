// End-to-end test: the real window, the real solver. Clicks and types like a user.
//   FEM3D_TEST_MODEL=<file.gguf>    also runs an analysis by chat with this model
//   FEM3D_TEST_SHOTS=<folder>       saves pictures of the window
#include <QPalette>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QStyleHints>
#include <QtTest>

#include "platform/debuglog.h"
#include "platform/qtplatform.h"
#include "viewmodels/chatviewmodel.h"
#include "viewmodels/commandsviewmodel.h"
#include "viewmodels/geometryviewmodel.h"
#include "viewmodels/settingsviewmodel.h"

#include <windows.h>
#include <tlhelp32.h>

using State = SettingsViewModel::State;

// The python.exe that this program has started; 0: none.
static qint64 solverProcessId()
{
    qint64 found = 0;
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof entry;
    for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry))
        if (entry.th32ParentProcessID == GetCurrentProcessId() && QString::fromWCharArray(entry.szExeFile) == "python.exe")
            found = entry.th32ProcessID;
    CloseHandle(snapshot);
    return found;
}

// Writes a structured ASCII .msh 4.1 Hex8 mesh of a box, for test models without relying on a mesher.
static QString writeHexMsh(const QString &path, double lx, double ly, double lz, int nx, int ny, int nz,
                           const char *solid = "part")
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return {};
    QTextStream out(&file);
    out.setRealNumberPrecision(12);
    const int numNodes = (nx + 1) * (ny + 1) * (nz + 1);
    const int numCells = nx * ny * nz;
    auto nodeId = [nx, ny](int i, int j, int k) { return (k * (ny + 1) + j) * (nx + 1) + i + 1; };
    out << "$MeshFormat\n4.1 0 8\n$EndMeshFormat\n"
        << "$PhysicalNames\n1\n3 1 \"" << solid << "\"\n$EndPhysicalNames\n"
        << "$Entities\n0 0 0 1\n1 0 0 0 " << lx << ' ' << ly << ' ' << lz << " 1 1 0\n$EndEntities\n"
        << "$Nodes\n1 " << numNodes << " 1 " << numNodes << "\n3 1 0 " << numNodes << '\n';
    for (int tag = 1; tag <= numNodes; ++tag)
        out << tag << '\n';
    for (int k = 0; k <= nz; ++k)
        for (int j = 0; j <= ny; ++j)
            for (int i = 0; i <= nx; ++i)
                out << (lx * i / nx) << ' ' << (ly * j / ny) << ' ' << (lz * k / nz) << '\n';
    out << "$EndNodes\n$Elements\n1 " << numCells << " 1 " << numCells << "\n3 1 5 " << numCells << '\n';
    const int corners[8][3] = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}, {0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}};
    int tag = 1;
    for (int k = 0; k < nz; ++k)
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) {
                out << tag++;
                for (const auto &c : corners)
                    out << ' ' << nodeId(i + c[0], j + c[1], k + c[2]);
                out << '\n';
            }
    out << "$EndElements\n";
    file.close();
    return path;
}

class TestWorkbench : public QObject
{
    Q_OBJECT

    QTemporaryDir m_tempDir;
    QtPlatform m_platform;
    workbench::SolverClient m_solver{m_platform};
    workbench::LlamaServer m_llama{m_platform};
    std::unique_ptr<CommandsViewModel> m_commands;
    std::unique_ptr<SettingsViewModel> m_settings;
    std::unique_ptr<ChatViewModel> m_chat;
    std::unique_ptr<GeometryViewModel> m_geometry;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;

    // Visible item whose 'property' has this value.
    QQuickItem *find(QQuickItem *root, const char *property, const QString &value)
    {
        if (!root->isVisible())
            return nullptr;
        if (root->property(property).toString() == value && root->inherits("QQuickAbstractButton"))
            return root;
        for (QQuickItem *child : root->childItems())
            if (QQuickItem *hit = find(child, property, value))
                return hit;
        return nullptr;
    }
    QQuickItem *input(QQuickItem *root, const QString &name)
    {
        if (!root->isVisible())
            return nullptr;
        const bool editor = root->inherits("QQuickTextInput") || root->inherits("QQuickTextEdit") || root->inherits("QQuickComboBox");
        if (editor && accessibleName(root) == name)
            return root;
        for (QQuickItem *child : root->childItems())
            if (QQuickItem *hit = input(child, name))
                return hit;
        return nullptr;
    }
    static QString accessibleName(QQuickItem *item)
    {
        for (QObject *child : item->children())
            if (child->inherits("QQuickAccessibleAttached"))
                return child->property("name").toString();
        return {};
    }
    void clickItem(QQuickItem *item)
    {
        QTest::mouseClick(m_window, Qt::LeftButton, {}, item->mapToScene({item->width() / 2, item->height() / 2}).toPoint());
        QTest::qWait(60);
    }
    bool click(const QString &text)
    {
        QQuickItem *item = nullptr;
        if (!QTest::qWaitFor([&] { return (item = find(m_window->contentItem(), "text", text)) != nullptr; }, 3000)) {
            qWarning() << "no button" << text;
            return false;
        }
        clickItem(item);
        return true;
    }
    bool type(const QString &field, const QString &text)
    {
        QQuickItem *item = nullptr;
        if (!QTest::qWaitFor([&] { return (item = input(m_window->contentItem(), field)) != nullptr; }, 3000)) {
            qWarning() << "no field" << field;
            return false;
        }
        clickItem(item);
        QTest::keySequence(m_window, QKeySequence::SelectAll);
        for (const QChar c : text)
            QTest::keyClick(m_window, c.toLatin1());
        return true;
    }
    bool finished(int count)
    {
        return QTest::qWaitFor([&] { return m_commands->activities().size() >= count && !m_commands->busy(); }, 60000);
    }
    QString result(const QString &label) const
    {
        for (const QVariant &row : m_commands->results())
            if (row.toMap().value("label") == label)
                return row.toMap().value("value").toString();
        return {};
    }
    void picture(const QString &name)
    {
        const QString folder = qEnvironmentVariable("FEM3D_TEST_SHOTS");
        QTest::qWait(200);
        if (!folder.isEmpty())
            m_window->grabWindow().save(folder + "/" + name + ".png");
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("FEMi3D");
        QCoreApplication::setApplicationName("WorkbenchTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings().clear();
        QQuickStyle::setStyle("Fusion");
        QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
        QTest::failOnWarning(QRegularExpression("qrc:|TypeError|ReferenceError|Unable to assign"));
        m_commands = std::make_unique<CommandsViewModel>(m_solver);
        m_settings = std::make_unique<SettingsViewModel>(m_solver, m_llama);
        m_chat = std::make_unique<ChatViewModel>(m_solver, m_llama);
        m_geometry = std::make_unique<GeometryViewModel>(m_solver);
        connect(m_settings.get(), &SettingsViewModel::solverChanged, m_commands.get(), &CommandsViewModel::solverChanged);
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_engine->setInitialProperties({{"commands", QVariant::fromValue(m_commands.get())},
                                        {"settings", QVariant::fromValue(m_settings.get())},
                                        {"chat", QVariant::fromValue(m_chat.get())},
                                        {"geometry", QVariant::fromValue(m_geometry.get())}});
        m_engine->loadFromModule("FEM3D.Workbench", "Main");
        QVERIFY(!m_engine->rootObjects().isEmpty());
        m_window = qobject_cast<QQuickWindow *>(m_engine->rootObjects().constFirst());
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        m_settings->startSolver();
        QTRY_VERIFY2_WITH_TIMEOUT(m_settings->solverState() == State::Ready || m_settings->solverState() == State::Failed, "timeout", 30000);
        QVERIFY2(m_settings->solverState() == State::Ready, qPrintable(m_settings->solverMessage()));
    }

    void logoIsInTheMenuBarAndTheTray()
    {
        auto *logo = m_window->findChild<QQuickItem *>("logo");
        QVERIFY(logo);
        QTRY_COMPARE(logo->property("status").toInt(), 1);      // Image.Ready
        auto *tray = m_window->findChild<QObject *>("trayIcon");
        QVERIFY(tray);
        QVERIFY(tray->property("visible").toBool());
    }

    void everyMenuShowsItsTabs()
    {
        auto *tabBar = m_window->findChild<QQuickItem *>("contextTabBar");
        QVERIFY(tabBar);
        QVERIFY(!tabBar->isVisible());                  // collapsed until a top-level menu is clicked

        const std::pair<const char *, const char *> expected[] = {
            {"File", "Result Directory"}, {"Settings", "Language Model"}, {"Meshing", "Generate Mesh"},
            {"Thermal Analysis", "Transient"}, {"Structural Analysis", "Supports"},
            {"Distortion Compensation", "Compensate"}, {"Geometry", "Check Geometry"}};
        for (const auto &[menu, tab] : expected) {
            QVERIFY(click(menu));
            QVERIFY(tabBar->isVisible());
            QVERIFY2(find(m_window->contentItem(), "text", tab), tab);
            picture(QString("menu_%1").arg(QString(menu).section(' ', 0, 0).toLower()));
        }

        // Clicking the active menu again hides the child tab bar; clicking it once more brings it back.
        QVERIFY(click("Geometry"));
        QVERIFY(!tabBar->isVisible());
        QVERIFY(!find(m_window->contentItem(), "text", "Check Geometry"));
        QVERIFY(click("Geometry"));
        QVERIFY(tabBar->isVisible());
        QVERIFY(find(m_window->contentItem(), "text", "Check Geometry"));
    }

    void outputUnrollsAndCollapses()
    {
        auto *drawer = m_window->findChild<QQuickItem *>("outputDrawer");
        QVERIFY(drawer);
        QVERIFY(!drawer->isVisible());                  // collapsed at the start
        const double full = drawer->property("fullHeight").toDouble();
        QVERIFY(full > 100);

        QVERIFY(click("Show output"));
        QTRY_VERIFY(drawer->height() > 0 && drawer->height() < full);   // it unrolls, it does not jump
        QTRY_COMPARE(drawer->height(), full);
        const double bottom = drawer->mapToScene({0, drawer->height()}).y();
        picture("output_open");
        QQuickItem *arrow = find(m_window->contentItem(), "text", "Hide output");
        QVERIFY(arrow);
        QVERIFY(qAbs(arrow->mapToScene({arrow->width() / 2, 0}).x() - m_window->width() / 2.0) <= 1);

        // Chat font size controls in the Conversation header adjust and clamp the persisted font size.
        const int initialFontSize = m_settings->chatFontSize();
        QVERIFY(click("A+"));
        QCOMPARE(m_settings->chatFontSize(), initialFontSize + 1);
        QVERIFY(click("A-"));
        QCOMPARE(m_settings->chatFontSize(), initialFontSize);

        QVERIFY(click("Hide output"));
        QTRY_VERIFY(drawer->height() > 0 && drawer->height() < full);
        QCOMPARE(drawer->mapToScene({0, drawer->height()}).y(), bottom);        // stays attached to the chat box
        QTRY_VERIFY(!drawer->isVisible());
        picture("output_collapsed");
    }

    QString sampleStepFile()
    {
        const QString repoStep = m_settings->solverRoot() + "/ThermalSolver/tests/python/data/welded-bracket.step";
        if (QFile::exists(repoStep))
            return repoStep;
        const QString generated = m_tempDir.filePath("plate.step");
        if (QFile::exists(generated))
            return generated;
        const auto spec = workbench::solverServer(m_settings->solverRoot().toStdString(), m_settings->python().toStdString());
        const QString script =
            "import sys\n"
            "from netgen.occ import Box, Cylinder, Z\n"
            "plate = Box((0, 0, 0), (20, 10, 3)) - Cylinder((14, 5, -1), Z, r=2.5, h=5)\n"
            "plate.WriteStep(sys.argv[1])\n";
        QProcess proc;
        proc.start(QString::fromStdString(spec.m_program), {"-c", script, generated});
        if (!proc.waitForFinished(30000) || proc.exitCode() != 0)
            return {};
        return generated;
    }

    void steadyBarWithButtons()
    {
        const QString barMesh = writeHexMsh(m_tempDir.filePath("bar.msh"), 0.1, 0.01, 0.01, 20, 2, 2, "bar");
        QVERIFY(!barMesh.isEmpty());
        QVERIFY(click("Meshing"));
        QVERIFY(click("Load Mesh"));
        QVERIFY(type("Scale", "abc"));
        QVERIFY(click("Apply"));
        QCOMPARE(m_commands->errors().size(), 2);       // missing path and invalid scale
        picture("form_errors");
        m_commands->setValue("path", barMesh);
        QVERIFY(type("Scale", "1"));
        QVERIFY(click("Apply"));
        QVERIFY(finished(1));
        QCOMPARE(result("Elements"), "80");
        QVERIFY(click("Check Mesh"));
        QVERIFY(finished(2));
        picture("check_geometry");

        QVERIFY(click("Thermal Analysis"));
        QVERIFY(click("Custom"));
        QVERIFY(type("Name", "steel"));
        QVERIFY(type("Conductivity", "50"));
        QVERIFY(click("Apply"));
        QVERIFY(finished(3));
        int runs = 3;
        for (const auto &[surface, kelvin] : {std::pair{"left", "400"}, std::pair{"right", "300"}}) {
            QVERIFY(click("Fixed Temperature"));
            QQuickItem *combo = nullptr;
            QTRY_VERIFY((combo = input(m_window->contentItem(), "Surface")));
            combo->forceActiveFocus();                   // choose with the keyboard: typing selects the entry
            const int wanted = combo->property("model").toList().indexOf(QVariant(QString(surface)));
            QVERIFY(wanted > 0);
            while (combo->property("currentIndex").toInt() != wanted)
                QTest::keyClick(m_window, combo->property("currentIndex").toInt() < wanted ? Qt::Key_Down : Qt::Key_Up);
            QVERIFY(type("Temperature", kelvin));
            if (runs == 3)
                picture("fixed_temperature");
            QVERIFY(click("Apply"));
            QVERIFY(finished(++runs));
            QVERIFY2(m_commands->activities().constFirst().toMap().value("ok").toBool(), qPrintable(result("Error")));
        }
        QVERIFY(click("Steady"));
        QVERIFY(click("Apply"));
        QVERIFY(finished(6));
        QCOMPARE(result("Converged"), "yes");
        const QString resultsFolder = result("Results folder");
        QVERIFY2(!resultsFolder.isEmpty() && QDir(resultsFolder).exists(), qPrintable(resultsFolder));
        QCOMPARE(m_commands->resultsFolder(), resultsFolder);
        QVERIFY(QFile::exists(resultsFolder + "/results.pvd"));
        QVERIFY(QFile::exists(resultsFolder + "/results_0000.vtu"));
        QVERIFY(click("Heat Flow"));
        QTRY_VERIFY(input(m_window->contentItem(), "Surface"));
        m_commands->setValue("surface", "left");
        QVERIFY(click("Apply"));
        QVERIFY(finished(7));
        QCOMPARE(result("Heat flow"), "5");             // k A dT / L = 50 * 1e-4 * 100 / 0.1 W
        picture("heat_flow");

        auto *drawer = m_window->findChild<QQuickItem *>("outputDrawer");
        QVERIFY(click("Query heat flow: show result"));
        QTRY_COMPARE(drawer->height(), drawer->property("fullHeight").toDouble());
        picture("results_open");
        QVERIFY(click("Hide output"));
        QTRY_VERIFY(!drawer->isVisible());
    }

    // The part of a picture of the 3D view that is not background; the buttons and axes in the right corners do not count.
    double drawn(const QImage &image) const
    {
        const auto *view = m_window->findChild<QQuickItem *>("partViewItem");
        const qreal scale = m_window->effectiveDevicePixelRatio();
        const QRect area = QRectF(view->mapToScene({0, 0}) * scale, view->size() * scale).toRect().intersected(image.rect());
        const QColor background = m_window->color();
        int count = 0;
        for (int y = area.top(); y <= area.bottom(); y += 3)
            for (int x = area.left(); x <= area.right() - 220 * scale; x += 3)
                count += qAbs(image.pixelColor(x, y).lightness() - background.lightness()) > 25;
        return count * 9.0 / (area.width() * area.height());
    }

    void partIsDrawnAndRotated()
    {
        auto *view = m_window->findChild<QQuickItem *>("partViewItem");
        QVERIFY(view);
        QTRY_VERIFY(m_geometry->file().endsWith(".obj"));           // the loaded bar mesh of the test before
        QTRY_VERIFY(drawn(m_window->grabWindow()) > 0.02);
        picture("view_mesh");

        QVERIFY(click("Geometry"));
        const QString stepPath = sampleStepFile();
        QVERIFY2(!stepPath.isEmpty(), "could not find or generate a sample STEP file");
        const int activityCount = int(m_commands->activities().size());
        m_solver.run("import_cad", workbench::Json{{"path", stepPath.toStdString()}});
        QVERIFY(finished(activityCount + 1) && m_commands->activities().constFirst().toMap().value("ok").toBool());
        QTRY_VERIFY2_WITH_TIMEOUT(m_geometry->file().endsWith(".brep"), qPrintable(m_geometry->message()), 20000);
        QCOMPARE(m_geometry->message(), QString());
        QTest::qWait(500);
        QCOMPARE(view->property("error").toString(), QString());
        const QImage before = m_window->grabWindow();
        QVERIFY(drawn(before) > 0.05);
        picture("view_part");

        const QPoint from = view->mapToScene({view->width() / 2, view->height() / 2}).toPoint();
        QTest::mousePress(m_window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 6; ++i)
            QTest::mouseMove(m_window, from + QPoint(20 * i, 5 * i), 15);
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, from + QPoint(120, 30));
        QTest::qWait(300);
        QVERIFY(m_window->grabWindow() != before);
        picture("view_rotated");

        QVERIFY(click("Show output"));                              // the output must cover the part, not the other way round
        auto *drawer = m_window->findChild<QQuickItem *>("outputDrawer");
        QTRY_COMPARE(drawer->height(), drawer->property("fullHeight").toDouble());
        const QImage covered = m_window->grabWindow();
        const QPointF middle = drawer->mapToScene({drawer->width() * 0.7, drawer->height() - 30}) * m_window->effectiveDevicePixelRatio();
        QCOMPARE(covered.pixelColor(middle.toPoint()).rgb(), drawer->property("panelColor").value<QColor>().rgb());
        picture("view_under_output");
        QVERIFY(click("Hide output"));
        QTRY_VERIFY(!drawer->isVisible());
        QVERIFY(click("Reset view"));
        picture("view_reset");

        // Visual CAD face picking before meshing, mesh overlay after meshing, and face picking after meshing.
        QVERIFY(m_geometry->hasCadFaces());
        QVERIFY(m_geometry->meshFile().isEmpty());
        QVERIFY(click("Define Surface"));
        auto pickAnyFace = [&]() -> bool {
            const QPointF offsets[] = {{0.5, 0.5}, {0.45, 0.55}, {0.55, 0.55}, {0.5, 0.65}, {0.4, 0.6}};
            for (const QPointF &offset : offsets) {
                const QPoint pos = view->mapToScene({view->width() * offset.x(), view->height() * offset.y()}).toPoint();
                QTest::mouseClick(m_window, Qt::LeftButton, {}, pos);
                if (QTest::qWaitFor([&] { return !m_geometry->selectedFaces().isEmpty(); }, 1000))
                    return true;
            }
            return false;
        };
        QVERIFY2(pickAnyFace(), "clicking the CAD part did not select a face");
        QVERIFY(type("Surface name", "picked_before"));
        const int beforeDefine = int(m_commands->activities().size());
        QVERIFY(click("Apply"));
        QVERIFY(finished(beforeDefine + 1));
        QVERIFY2(m_commands->activities().constFirst().toMap().value("ok").toBool(), qPrintable(result("Error")));
        QTRY_VERIFY(m_geometry->selectedFaces().isEmpty());
        // The Defined surfaces table immediately lists the pending CAD surface before meshing.
        auto hasListedSurface = [&](const QString &name) {
            for (const QVariant &entry : m_commands->definedSurfaces())
                if (entry.toMap().value("name").toString() == name)
                    return true;
            return false;
        };
        QTRY_VERIFY(hasListedSurface("picked_before"));
        auto *table = m_window->findChild<QQuickItem *>("definedSurfacesTable");
        QVERIFY(table && table->isVisible());
        picture("define_surface_pending");

        // Generate a mesh: CAD .brep stays active and the surface mesh .obj is overlaid on top.
        QVERIFY(click("Meshing"));
        QVERIFY(click("Generate Mesh"));
        QCOMPARE(m_commands->value("quadratic"), QString("true"));
        QVERIFY(click("Off"));
        QCOMPARE(m_commands->value("quadratic"), QString("false"));
        QVERIFY(click("On"));
        QCOMPARE(m_commands->value("quadratic"), QString("true"));
        QVERIFY(type("Element size", "0.012"));
        const int beforeMesh = int(m_commands->activities().size());
        QVERIFY(click("Apply"));
        QVERIFY(finished(beforeMesh + 1));
        QVERIFY2(m_commands->activities().constFirst().toMap().value("ok").toBool(), qPrintable(result("Error")));
        QTRY_VERIFY2_WITH_TIMEOUT(m_geometry->meshFile().endsWith(".obj"), qPrintable(m_geometry->message()), 20000);
        QVERIFY(m_geometry->file().endsWith(".brep"));
        QTest::qWait(400);
        const QImage withOverlay = m_window->grabWindow();
        picture("view_mesh_overlay");
        QVERIFY(click("Show mesh"));
        QTest::qWait(400);
        QVERIFY(m_window->grabWindow() != withOverlay);
        QVERIFY(click("Show mesh"));
        QTest::qWait(200);

        auto hasSurface = [&](const char *name) {
            for (const auto &surface : m_solver.model().value("surfaces", workbench::Json::array()))
                if (surface.value("name", std::string()) == name)
                    return true;
            return false;
        };
        QVERIFY(hasSurface("picked_before"));

        // Pick another face after meshing and name it immediately.
        QVERIFY(click("Define Surface"));
        QVERIFY2(pickAnyFace(), "clicking the meshed CAD part did not select a face");
        QVERIFY(type("Surface name", "picked_after"));
        const int beforePost = int(m_commands->activities().size());
        QVERIFY(click("Apply"));
        QVERIFY(finished(beforePost + 1));
        QVERIFY2(m_commands->activities().constFirst().toMap().value("ok").toBool(), qPrintable(result("Error")));
        QVERIFY(hasSurface("picked_after"));
        QTRY_VERIFY(hasListedSurface("picked_after"));
        QVERIFY(hasListedSurface("picked_before"));
        QVERIFY(hasListedSurface("exterior"));
        picture("define_surface_table");

        QVERIFY(click("Thermal Analysis"));
    }

    // The three things that must never go wrong for the user: a solve can be watched and cancelled, and it can crash.
    void solveShowsProgressAndCanBeCancelled()
    {
        const QString blockMesh = writeHexMsh(m_tempDir.filePath("block.msh"), 0.05, 0.05, 0.05, 10, 10, 10, "block");
        QVERIFY(!blockMesh.isEmpty());
        const auto run = [&](const char *tool, const workbench::Json &arguments) {
            const int before = int(m_commands->activities().size());
            m_solver.run(tool, arguments);
            return finished(before + 1) && m_commands->activities().constFirst().toMap().value("ok").toBool();
        };
        QVERIFY(run("load_mesh", workbench::Json{{"path", blockMesh.toStdString()}}));
        QVERIFY(run("set_material", workbench::Json::parse(R"({"name":"steel","conductivity":50,"density":7900,"specific_heat":480})")));
        QVERIFY(click("Transient"));
        QVERIFY(type("End time", "90000"));
        QVERIFY(type("Time step", "1"));
        const int before = int(m_commands->activities().size());
        QVERIFY(click("Apply"));
        QTRY_VERIFY(m_commands->progress() > 0);
        QVERIFY(m_commands->progressText().contains("Time step"));
        auto *bar = m_window->findChild<QQuickItem *>("solverProgress");
        QVERIFY(bar && bar->isVisible());
        picture("solve_progress");
        QVERIFY(click("Cancel"));
        QVERIFY(finished(before + 1));
        QCOMPARE(result("Error"), "cancelled by the user");
        QVERIFY(!bar->isVisible());
        QCOMPARE(m_settings->solverState(), State::Ready);
    }

    void crashOfTheSolverKeepsTheWindowAndTheModel()
    {
        const int before = int(m_commands->activities().size());
        QVERIFY(m_solver.model().is_object());
        const auto nodes = m_solver.model()["nodes"];
        m_solver.run("solve_transient", {{"end_time", 90000}, {"time_step", 1}});
        QTRY_VERIFY(m_commands->progress() > 0);
        const qint64 id = solverProcessId();
        QVERIFY(id > 0);
        QCOMPARE(QProcess::execute("taskkill", {"/F", "/PID", QString::number(id)}), 0);
        QVERIFY(finished(before + 1));
        QVERIFY(!m_commands->activities().constFirst().toMap().value("ok").toBool());
        QTRY_COMPARE_WITH_TIMEOUT(m_settings->solverState(), State::Ready, 30000);
        QVERIFY(m_settings->solverMessage().contains("restarted"));
        QVERIFY(m_solver.model().is_object() && m_solver.model()["nodes"] == nodes);
        picture("solver_restarted");
    }

    void solverErrorsAreShown()
    {
        const int before = int(m_commands->activities().size());
        QVERIFY(click("Temperature"));
        m_commands->setValue("stat", "at_point");
        QVERIFY(click("Apply"));
        QVERIFY(finished(before + 1));
        QVERIFY(!m_commands->activities().constFirst().toMap().value("ok").toBool());
        QVERIFY(!result("Error").isEmpty());
        picture("solver_error");
    }

    void longOutputHasAScrollBar()
    {
        const QSize before = m_window->size();
        m_window->resize(m_window->minimumSize());
        QVERIFY(click("Query temperature failed: show error"));
        auto *drawer = m_window->findChild<QQuickItem *>("outputDrawer");
        QTRY_COMPARE(drawer->height(), drawer->property("fullHeight").toDouble());
        auto *history = m_window->findChild<QQuickItem *>("runHistory");
        QVERIFY(history);
        QTRY_VERIFY(history->property("contentHeight").toDouble() > history->height());
        QQuickItem *bar = nullptr;
        for (QQuickItem *child : history->childItems())
            if (child->inherits("QQuickScrollBar"))
                bar = child;
        QVERIFY(bar);
        QTest::qWait(1500);                             // must not fade out
        QVERIFY(bar->isVisible() && bar->opacity() == 1);
        picture("scrollbar");
        const QPoint top = bar->mapToScene({bar->width() / 2, 8}).toPoint();
        QTest::mousePress(m_window, Qt::LeftButton, {}, top);
        QTest::mouseMove(m_window, top + QPoint(0, 20));
        QTest::mouseMove(m_window, top + QPoint(0, int(bar->height())));
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, top + QPoint(0, int(bar->height())));
        QTRY_VERIFY(history->property("atYEnd").toBool());
        picture("scrollbar_end");
        QVERIFY(click("Hide output"));
        QTRY_VERIFY(!drawer->isVisible());
        m_window->resize(before);
    }

    void followsTheSystemColours()
    {
        auto *hints = QGuiApplication::styleHints();
        for (const auto &[scheme, name] : {std::pair{Qt::ColorScheme::Dark, "dark"}, std::pair{Qt::ColorScheme::Light, "light"}}) {
            hints->setColorScheme(scheme);
            const bool dark = scheme == Qt::ColorScheme::Dark;
            QTRY_COMPARE(m_window->color().lightnessF() < 0.5, dark);
            QVERIFY(click("Heat Flow"));
            picture(QString("scheme_%1").arg(name));
            QVERIFY(click("Query temperature failed: show error"));
            QTest::qWait(1000);
            picture(QString("scheme_%1_output").arg(name));
            QVERIFY(click("Hide output"));
            QTest::qWait(1000);
        }
        hints->unsetColorScheme();
    }

    void debugLogIsWrittenWhileItExists()
    {
        QTemporaryDir folder(QDir::tempPath() + QString::fromUtf8("/fem3d_log_\xC3\xBC_XXXXXX"));      // u umlaut: user names have such letters
        const auto restart = [&] {
            m_settings->startSolver();
            return QTest::qWaitFor([&] { return m_settings->solverState() == State::Ready; }, 30000);
        };
        const auto text = [&](const char *name) {
            QFile file(folder.filePath(name));
            return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
        };
        {
            const DebugLog log(folder.path());
            QVERIFY(restart());
            const int before = int(m_commands->activities().size());
            m_solver.run("list_materials", workbench::Json::object());
            QVERIFY(finished(before + 1));
            QCOMPARE(QProcess::execute("taskkill", {"/F", "/PID", QString::number(solverProcessId())}), 0);
            QTRY_VERIFY(m_settings->solverState() != State::Ready);
            QTRY_COMPARE_WITH_TIMEOUT(m_settings->solverState(), State::Ready, 30000);
        }
        QVERIFY(text("workbench.log").contains("python.exe has ended"));
        QVERIFY(text("solver.log").contains("list_materials"));
        const QString workbench = text("workbench.log"), solver = text("solver.log");
        QVERIFY(restart());                                     // logging is off again
        QCOMPARE(text("workbench.log"), workbench);
        QVERIFY(text("solver.log").count(" start, Python") == solver.count(" start, Python"));
    }

    void analysisByChat()
    {
        const QString model = qEnvironmentVariable("FEM3D_TEST_MODEL");
        if (model.isEmpty())
            QSKIP("set FEM3D_TEST_MODEL to a GGUF file to test the chat");
        m_settings->setModelPath(model);
        QCOMPARE(m_settings->modelPath(), model);
        QVERIFY(click("Settings"));
        QVERIFY(click("Language Model"));
        picture("llm_settings");
        QVERIFY(click("Load model"));
        QTRY_VERIFY_WITH_TIMEOUT(m_settings->llmState() == State::Ready || m_settings->llmState() == State::Failed, 300000);
        QVERIFY2(m_settings->llmState() == State::Ready, qPrintable(m_settings->llmMessage()));

        const QString chatMesh = writeHexMsh(m_tempDir.filePath("chat_bar.msh"), 0.2, 0.02, 0.02, 20, 2, 2, "bar");
        QFile file(qEnvironmentVariable("FEM3D_TEST_PROMPT"));
        const QString prompt = !file.fileName().isEmpty() && file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).simplified()
            : QString("Load the mesh file %1 (a copper-like bar 200 x 20 x 20 mm), k = 400 W/(m K). The left end is at "
                      "100 degC and the right end at 0 degC. How much heat flows into the left end?").arg(chatMesh);
        QVERIFY(type("Message to the assistant", prompt));
        QVERIFY(click("Send"));
        QVERIFY(m_chat->running());
        QVERIFY(m_window->findChild<QQuickItem *>("outputDrawer")->property("open").toBool());  // sending shows the output
        QTest::qWait(6000);
        picture("chat_running");
        QTRY_VERIFY_WITH_TIMEOUT(!m_chat->running(), 590000);
        picture("chat_done");
        for (int i = 0; i < m_chat->rowCount(); ++i) {
            const auto index = m_chat->index(i);
            qInfo().noquote() << m_chat->data(index, ChatViewModel::KindRole).toInt() << m_chat->data(index, ChatViewModel::TextRole).toString()
                              << (m_chat->data(index, ChatViewModel::FailedRole).toBool() ? "FAILED" : "")
                              << m_chat->data(index, ChatViewModel::DetailRole).toString().left(300).simplified();
        }
        const auto last = m_chat->index(m_chat->rowCount() - 1);
        QCOMPARE(m_chat->data(last, ChatViewModel::KindRole).toInt(), int(ChatViewModel::Assistant));
        // Default problem: 400 * 4e-4 * 100 / 0.2 = 80 W
        const double expected = qEnvironmentVariable("FEM3D_TEST_ANSWER", "80").toDouble();
        bool found = false; // some number in the answer within 0.05 %: the model rounds as it likes
        auto numbers = QRegularExpression("\\d+(\\.\\d+)?").globalMatch(m_chat->data(last, ChatViewModel::TextRole).toString());
        while (!found && numbers.hasNext())
            found = qAbs(numbers.next().captured().toDouble() - expected) <= 5e-4 * expected;
        QVERIFY2(found, "wrong or missing number in the answer");
    }

    void cleanupTestCase()
    {
        m_engine.reset();
        m_llama.m_onStateChanged = nullptr;
        m_solver.m_callbacks = {};
        m_solver.stop();
        m_llama.stop();
        QSettings().clear();
    }
};

int main(int argc, char *argv[])
{
    qputenv("QTEST_FUNCTION_TIMEOUT", "900000");        // loading a model and a chat take minutes
    QGuiApplication app(argc, argv);
    TestWorkbench test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_workbench.moc"
