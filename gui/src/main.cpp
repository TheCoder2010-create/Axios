#include "axios/core/config.hpp"
#include "axios/core/runtime.hpp"
#include "axios/core/runtime_api.hpp"
#include "axios_gui/backend_bridge.hpp"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName("AXIOS");
    QGuiApplication::setOrganizationName("AXIOS");
    QQuickStyle::setStyle("Basic");

    auto cfg_res = axios::core::ConfigLoader::load_or_default("config/axios.json");
    axios::core::AxiosConfig cfg =
        cfg_res.ok() ? cfg_res.value() : axios::core::AxiosConfig::defaults();

    axios::core::Runtime runtime;
    (void)runtime.initialize(cfg, false);

    auto service = axios::core::create_runtime_service(runtime.config());
    axios::gui::BackendBridge bridge(std::move(service));

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("axiosBridge", &bridge);

    const QUrl url(QStringLiteral("qrc:/AxiosGui/qml/Main.qml"));
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed,
        &app, []() { QCoreApplication::exit(-1); }, Qt::QueuedConnection);
    engine.load(url);

    return app.exec();
}
