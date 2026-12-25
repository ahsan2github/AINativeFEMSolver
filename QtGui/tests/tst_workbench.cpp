// End-to-end test: the real window, the real solver. Clicks and types like a user.
//   FEM3D_TEST_MODEL=<file.gguf>    also runs an analysis by chat with this model
//   FEM3D_TEST_SHOTS=<folder>       saves pictures of the window
#include <QPalette>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QStyleHints>
#include <QtTest>

#include "platform/qtplatform.h"
#include "viewmodels/chatviewmodel.h"
#include "viewmodels/commandsviewmodel.h"
#include "viewmodels/geometryviewmodel.h"
#include "viewmodels/settingsviewmodel.h"

using State = SettingsViewModel::State;

class TestWorkbench : public QObject
{
    Q_OBJECT

    QtPlatform platform;
    workbench::SolverService solver{platform};
    workbench::LlamaServer llama{platform};
    workbench::Agent agent{platform, solver};
    std::unique_ptr<CommandsViewModel> commands;
    std::unique_ptr<SettingsViewModel> settings;
    std::unique_ptr<ChatViewModel> chat;
    std::unique_ptr<GeometryViewModel> geometry;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *window = nullptr;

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
        QTest::mouseClick(window, Qt::LeftButton, {}, item->mapToScene({item->width() / 2, item->height() / 2}).toPoint());
        QTest::qWait(60);
    }
    bool click(const QString &text)
    {
        QQuickItem *item = nullptr;
        if (!QTest::qWaitFor([&] { return (item = find(window->contentItem(), "text", text)) != nullptr; }, 3000)) {
            qWarning() << "no button" << text;
            return false;
        }
        clickItem(item);
        return true;
    }
    bool type(const QString &field, const QString &text)
    {
        QQuickItem *item = nullptr;
        if (!QTest::qWaitFor([&] { return (item = input(window->contentItem(), field)) != nullptr; }, 3000)) {
            qWarning() << "no field" << field;
            return false;
        }
        clickItem(item);
        QTest::keySequence(window, QKeySequence::SelectAll);
        for (const QChar c : text)
            QTest::keyClick(window, c.toLatin1());
        return true;
    }
    bool finished(int count)
    {
        return QTest::qWaitFor([&] { return commands->activities().size() >= count && !commands->busy(); }, 60000);
    }
    QString result(const QString &label) const
    {
        for (const QVariant &row : commands->results())
            if (row.toMap().value("label") == label)
                return row.toMap().value("value").toString();
        return {};
    }
    void picture(const QString &name)
    {
        const QString folder = qEnvironmentVariable("FEM3D_TEST_SHOTS");
        QTest::qWait(200);
        if (!folder.isEmpty())
            window->grabWindow().save(folder + "/" + name + ".png");
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("FEM3D");
        QCoreApplication::setApplicationName("WorkbenchTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings().clear();
        QQuickStyle::setStyle("Fusion");
        QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
        QTest::failOnWarning(QRegularExpression("qrc:|TypeError|ReferenceError|Unable to assign"));
        commands = std::make_unique<CommandsViewModel>(solver);
        settings = std::make_unique<SettingsViewModel>(solver, llama);
        chat = std::make_unique<ChatViewModel>(agent, llama);
        geometry = std::make_unique<GeometryViewModel>(solver);
        connect(settings.get(), &SettingsViewModel::solverChanged, commands.get(), &CommandsViewModel::solverChanged);
        engine = std::make_unique<QQmlApplicationEngine>();
        engine->setInitialProperties({{"commands", QVariant::fromValue(commands.get())},
                                      {"settings", QVariant::fromValue(settings.get())},
                                      {"chat", QVariant::fromValue(chat.get())},
                                      {"geometry", QVariant::fromValue(geometry.get())}});
        engine->loadFromModule("FEM3D.Workbench", "Main");
        QVERIFY(!engine->rootObjects().isEmpty());
        window = qobject_cast<QQuickWindow *>(engine->rootObjects().constFirst());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        settings->startSolver();
        QTRY_VERIFY2_WITH_TIMEOUT(settings->solverState() == State::Ready || settings->solverState() == State::Failed, "timeout", 30000);
        QVERIFY2(settings->solverState() == State::Ready, qPrintable(settings->solverMessage()));
    }

    void everyMenuShowsItsTabs()
    {
        const std::pair<const char *, const char *> expected[] = {
            {"Settings", "Language Model"}, {"Meshing", "Generate Mesh"}, {"Thermal Analysis", "Transient"},
            {"Structural Analysis", "Supports"}, {"Distortion Compensation", "Compensate"}, {"Geometry", "Check Geometry"}};
        for (const auto &[menu, tab] : expected) {
            QVERIFY(click(menu));
            QVERIFY2(find(window->contentItem(), "text", tab), tab);
            picture(QString("menu_%1").arg(QString(menu).section(' ', 0, 0).toLower()));
        }
    }

    void outputUnrollsAndCollapses()
    {
        auto *drawer = window->findChild<QQuickItem *>("outputDrawer");
        QVERIFY(drawer);
        QVERIFY(!drawer->isVisible());                  // collapsed at the start
        const double full = drawer->property("fullHeight").toDouble();
        QVERIFY(full > 100);

        QVERIFY(click("Show output"));
        QTRY_VERIFY(drawer->height() > 0 && drawer->height() < full);   // it unrolls, it does not jump
        QTRY_COMPARE(drawer->height(), full);
        const double bottom = drawer->mapToScene({0, drawer->height()}).y();
        picture("output_open");
        QQuickItem *arrow = find(window->contentItem(), "text", "Hide output");
        QVERIFY(arrow);
        QVERIFY(qAbs(arrow->mapToScene({arrow->width() / 2, 0}).x() - window->width() / 2.0) <= 1);

        QVERIFY(click("Hide output"));
        QTRY_VERIFY(drawer->height() > 0 && drawer->height() < full);
        QCOMPARE(drawer->mapToScene({0, drawer->height()}).y(), bottom);        // stays attached to the chat box
        QTRY_VERIFY(!drawer->isVisible());
        picture("output_collapsed");
    }

    void steadyBarWithButtons()
    {
        QVERIFY(click("Geometry"));
        QVERIFY(click("Voxel Block"));
        QVERIFY(type("Size", "0.1, 0.01"));
        QVERIFY(click("Run"));
        QCOMPARE(commands->errors().size(), 2);         // two numbers instead of three, and no voxel size
        picture("form_errors");
        QVERIFY(type("Size", "0.1, 0.01, 0.01"));
        QVERIFY(type("Voxel size", "0.005"));
        QVERIFY(click("Run"));
        QVERIFY(finished(1));
        QCOMPARE(result("Voxels"), "20, 2, 2");
        QVERIFY(click("Check Geometry"));
        QVERIFY(finished(2));
        picture("check_geometry");

        QVERIFY(click("Thermal Analysis"));
        QVERIFY(click("Custom"));
        QVERIFY(type("Name", "steel"));
        QVERIFY(type("Conductivity", "50"));
        QVERIFY(click("Run"));
        QVERIFY(finished(3));
        int runs = 3;
        for (const auto &[surface, kelvin] : {std::pair{"left", "400"}, std::pair{"right", "300"}}) {
            QVERIFY(click("Fixed Temperature"));
            QQuickItem *combo = nullptr;
            QTRY_VERIFY((combo = input(window->contentItem(), "Surface")));
            combo->forceActiveFocus();                   // choose with the keyboard: typing selects the entry
            const int wanted = combo->property("model").toList().indexOf(QVariant(QString(surface)));
            QVERIFY(wanted > 0);
            while (combo->property("currentIndex").toInt() != wanted)
                QTest::keyClick(window, combo->property("currentIndex").toInt() < wanted ? Qt::Key_Down : Qt::Key_Up);
            QVERIFY(type("Temperature", kelvin));
            if (runs == 3)
                picture("fixed_temperature");
            QVERIFY(click("Run"));
            QVERIFY(finished(++runs));
            QVERIFY2(commands->activities().constFirst().toMap().value("ok").toBool(), qPrintable(result("Error")));
        }
        QVERIFY(click("Steady"));
        QVERIFY(click("Run"));
        QVERIFY(finished(6));
        QCOMPARE(result("Converged"), "yes");
        QVERIFY(click("Heat Flow"));
        QTRY_VERIFY(input(window->contentItem(), "Surface"));
        commands->setValue("surface", "left");
        QVERIFY(click("Run"));
        QVERIFY(finished(7));
        QCOMPARE(result("Heat flow"), "5");             // k A dT / L = 50 * 1e-4 * 100 / 0.1 W
        picture("heat_flow");

        auto *drawer = window->findChild<QQuickItem *>("outputDrawer");
        QVERIFY(click("Query heat flow: show result"));
        QTRY_COMPARE(drawer->height(), drawer->property("fullHeight").toDouble());
        picture("results_open");
        QVERIFY(click("Hide output"));
        QTRY_VERIFY(!drawer->isVisible());
    }

    // The part of a picture of the 3D view that is not background; the buttons and axes in the right corners do not count.
    double drawn(const QImage &image) const
    {
        const auto *view = window->findChild<QQuickItem *>("partViewItem");
        const qreal scale = window->effectiveDevicePixelRatio();
        const QRect area = QRectF(view->mapToScene({0, 0}) * scale, view->size() * scale).toRect().intersected(image.rect());
        const QColor background = window->color();
        int count = 0;
        for (int y = area.top(); y <= area.bottom(); y += 3)
            for (int x = area.left(); x <= area.right() - 220 * scale; x += 3)
                count += qAbs(image.pixelColor(x, y).lightness() - background.lightness()) > 25;
        return count * 9.0 / (area.width() * area.height());
    }

    void partIsDrawnAndRotated()
    {
        auto *view = window->findChild<QQuickItem *>("partViewItem");
        QVERIFY(view);
        QTRY_VERIFY(geometry->file().endsWith(".obj"));             // the voxel bar of the test before
        QTRY_VERIFY(drawn(window->grabWindow()) > 0.02);
        picture("view_voxels");

        QVERIFY(click("Geometry"));
        const auto run = [&](const char *tool, const char *arguments) {
            const int before = int(commands->activities().size());
            solver.run(tool, workbench::Json::parse(arguments), workbench::Origin::User);
            return finished(before + 1) && commands->activities().constFirst().toMap().value("ok").toBool();
        };
        QVERIFY(run("create_part", "{}"));
        QTRY_VERIFY(geometry->file().isEmpty());
        QVERIFY(run("add_box", R"({"name":"plate","min":[0,0,0],"max":[0.02,0.01,0.003]})"));
        QTRY_VERIFY2_WITH_TIMEOUT(geometry->file().endsWith(".brep"), qPrintable(geometry->message()), 20000);
        const QString plate = geometry->file();
        QVERIFY(run("subtract_cylinder", R"({"name":"hole","center":[0.014,0.005,0],"axis":"z","radius":0.0025})"));
        QTRY_VERIFY_WITH_TIMEOUT(geometry->file() != plate, 20000);
        QCOMPARE(geometry->message(), QString());
        QTest::qWait(500);
        QCOMPARE(view->property("error").toString(), QString());
        const QImage before = window->grabWindow();
        QVERIFY(drawn(before) > 0.1);
        picture("view_part");

        const QPoint from = view->mapToScene({view->width() / 2, view->height() / 2}).toPoint();
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 6; ++i)
            QTest::mouseMove(window, from + QPoint(20 * i, 5 * i), 15);
        QTest::mouseRelease(window, Qt::LeftButton, {}, from + QPoint(120, 30));
        QTest::qWait(300);
        QVERIFY(window->grabWindow() != before);
        picture("view_rotated");

        QVERIFY(click("Show output"));                              // the output must cover the part, not the other way round
        auto *drawer = window->findChild<QQuickItem *>("outputDrawer");
        QTRY_COMPARE(drawer->height(), drawer->property("fullHeight").toDouble());
        const QImage covered = window->grabWindow();
        const QPointF middle = drawer->mapToScene({drawer->width() * 0.7, drawer->height() - 30}) * window->effectiveDevicePixelRatio();
        QCOMPARE(covered.pixelColor(middle.toPoint()).rgb(), QGuiApplication::palette().color(QPalette::Window).rgb());
        picture("view_under_output");
        QVERIFY(click("Hide output"));
        QTRY_VERIFY(!drawer->isVisible());
        QVERIFY(click("Reset view"));
        picture("view_reset");
        QVERIFY(click("Thermal Analysis"));
    }

    void solverErrorsAreShown()
    {
        const int before = int(commands->activities().size());
        QVERIFY(click("Temperature"));
        commands->setValue("stat", "at_point");
        QVERIFY(click("Run"));
        QVERIFY(finished(before + 1));
        QVERIFY(!commands->activities().constFirst().toMap().value("ok").toBool());
        QVERIFY(!result("Error").isEmpty());
        picture("solver_error");
    }

    void longOutputHasAScrollBar()
    {
        const QSize before = window->size();
        window->resize(window->minimumSize());
        QVERIFY(click("Query temperature failed: show error"));
        auto *drawer = window->findChild<QQuickItem *>("outputDrawer");
        QTRY_COMPARE(drawer->height(), drawer->property("fullHeight").toDouble());
        auto *history = window->findChild<QQuickItem *>("runHistory");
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
        QTest::mousePress(window, Qt::LeftButton, {}, top);
        QTest::mouseMove(window, top + QPoint(0, 20));
        QTest::mouseMove(window, top + QPoint(0, int(bar->height())));
        QTest::mouseRelease(window, Qt::LeftButton, {}, top + QPoint(0, int(bar->height())));
        QTRY_VERIFY(history->property("atYEnd").toBool());
        picture("scrollbar_end");
        QVERIFY(click("Hide output"));
        QTRY_VERIFY(!drawer->isVisible());
        window->resize(before);
    }

    void followsTheSystemColours()
    {
        auto *hints = QGuiApplication::styleHints();
        for (const auto &[scheme, name] : {std::pair{Qt::ColorScheme::Dark, "dark"}, std::pair{Qt::ColorScheme::Light, "light"}}) {
            hints->setColorScheme(scheme);
            const bool dark = scheme == Qt::ColorScheme::Dark;
            QTRY_COMPARE(window->color().lightnessF() < 0.5, dark);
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

    void analysisByChat()
    {
        const QString model = qEnvironmentVariable("FEM3D_TEST_MODEL");
        if (model.isEmpty())
            QSKIP("set FEM3D_TEST_MODEL to a GGUF file to test the chat");
        settings->setModelPath(model);
        QCOMPARE(settings->modelPath(), model);
        QVERIFY(click("Settings"));
        QVERIFY(click("Language Model"));
        picture("llm_settings");
        QVERIFY(click("Load model"));
        QTRY_VERIFY_WITH_TIMEOUT(settings->llmState() == State::Ready || settings->llmState() == State::Failed, 300000);
        QVERIFY2(settings->llmState() == State::Ready, qPrintable(settings->llmMessage()));

        QFile file(qEnvironmentVariable("FEM3D_TEST_PROMPT"));
        const QString prompt = !file.fileName().isEmpty() && file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).simplified()
            : QStringLiteral("Start a new model: a copper-like bar 200 x 20 x 20 mm, k = 400 W/(m K), voxel size 5 mm. The left end is at "
                             "100 degC and the right end at 0 degC. How much heat flows into the left end?");
        QVERIFY(type("Message to the assistant", prompt));
        QVERIFY(click("Send"));
        QVERIFY(chat->running());
        QVERIFY(window->findChild<QQuickItem *>("outputDrawer")->property("open").toBool());    // sending shows the output
        QTest::qWait(6000);
        picture("chat_running");
        QTRY_VERIFY_WITH_TIMEOUT(!chat->running(), 590000);
        picture("chat_done");
        for (int i = 0; i < chat->rowCount(); ++i) {
            const auto index = chat->index(i);
            qInfo().noquote() << chat->data(index, ChatViewModel::KindRole).toInt() << chat->data(index, ChatViewModel::TextRole).toString()
                              << (chat->data(index, ChatViewModel::FailedRole).toBool() ? "FAILED" : "")
                              << chat->data(index, ChatViewModel::DetailRole).toString().left(300).simplified();
        }
        const auto last = chat->index(chat->rowCount() - 1);
        QCOMPARE(chat->data(last, ChatViewModel::KindRole).toInt(), int(ChatViewModel::Assistant));
        // Default problem: 400 * 4e-4 * 100 / 0.2 = 80 W
        const double expected = qEnvironmentVariable("FEM3D_TEST_ANSWER", "80").toDouble();
        bool found = false; // some number in the answer within 0.05 %: the model rounds as it likes
        auto numbers = QRegularExpression("\\d+(\\.\\d+)?").globalMatch(chat->data(last, ChatViewModel::TextRole).toString());
        while (!found && numbers.hasNext())
            found = qAbs(numbers.next().captured().toDouble() - expected) <= 5e-4 * expected;
        QVERIFY2(found, "wrong or missing number in the answer");
    }

    void cleanupTestCase()
    {
        engine.reset();
        agent.stop();
        llama.onStateChanged = nullptr;
        solver.onStateChanged = solver.onModelChanged = solver.onBusyChanged = solver.onGeometryChanged = nullptr;
        solver.onActivity = nullptr;
        solver.stop();
        llama.stop();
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
