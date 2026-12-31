#include "axios_gui/backend_bridge.hpp"

#include <QMetaObject>

namespace axios::gui {

namespace {
constexpr double kMiB = 1024.0 * 1024.0;
}

BackendBridge::BackendBridge(std::unique_ptr<core::IRuntimeService> runtime, QObject* parent)
    : QObject(parent), runtime_(std::move(runtime)) {
    connect(&poll_timer_, &QTimer::timeout, this, &BackendBridge::refreshAll);
    poll_timer_.start(1500);
    refreshAll();
}

BackendBridge::~BackendBridge() {
    poll_timer_.stop();
    cancel_flag_.store(true);
    joinWorker();
}

void BackendBridge::joinWorker() {
    if (worker_.joinable()) {
        worker_.join();
    }
}

void BackendBridge::setStatus(const QString& msg) {
    status_message_ = msg;
    emit statusMessageChanged();
}

QString BackendBridge::versionBanner() const {
    return runtime_ ? QString::fromStdString(runtime_->version_banner()) : QString("AXIOS");
}

bool BackendBridge::preferGpu() const {
    return runtime_ ? runtime_->config().inference.prefer_gpu : true;
}

int BackendBridge::maxVramMib() const {
    return runtime_ ? static_cast<int>(runtime_->config().memory.max_vram_mb) : 5120;
}

int BackendBridge::defaultContextLength() const {
    return runtime_ ? static_cast<int>(runtime_->config().inference.default_context_length) : 4096;
}

void BackendBridge::refreshAll() {
    if (!runtime_) return;

    if (auto hw = runtime_->hardware_snapshot(); hw.ok()) {
        const auto& s = hw.value();
        cpu_name_ = QString::fromStdString(s.cpu.model_name);
        cpu_usage_pct_ = s.cpu.utilization_percent.value_or(0.0);
        ram_used_mib_ = static_cast<double>(s.memory.used_bytes) / kMiB;
        ram_total_mib_ = static_cast<double>(s.memory.total_bytes) / kMiB;
        gpu_available_ = s.gpu.available && !s.gpu.devices.empty();
        if (gpu_available_) {
            const auto& g = s.gpu.devices[0];
            gpu_name_ = QString::fromStdString(g.name);
            vram_used_mib_ = static_cast<double>(g.vram_used_bytes) / kMiB;
            vram_total_mib_ = static_cast<double>(g.vram_total_bytes) / kMiB;
            gpu_util_pct_ = static_cast<int>(g.gpu_utilization_percent.value_or(0));
            gpu_temp_c_ = static_cast<int>(g.temperature_celsius.value_or(0));
        } else {
            gpu_name_ = QString::fromStdString("Unavailable (" + s.gpu.unavailable_reason + ")");
            vram_used_mib_ = 0.0;
            vram_total_mib_ = 0.0;
            gpu_util_pct_ = 0;
            gpu_temp_c_ = 0;
        }
    }

    if (auto mem = runtime_->memory_report(); mem.ok()) {
        vram_pressure_ = QString::fromStdString(memory::pressure_level_to_string(mem.value().vram_pressure));
        ram_pressure_ = QString::fromStdString(memory::pressure_level_to_string(mem.value().ram_pressure));
    }

    inference_status_ = QString::fromStdString(
        inference::execution_status_to_string(runtime_->inference_status()));
    emit telemetryChanged();

    const auto active = runtime_->active_model_id();
    active_model_id_ = active.has_value() ? QString::fromStdString(*active) : QString("");

    QVariantList mlist;
    for (const auto& m : runtime_->list_models()) {
        QVariantMap row;
        row["id"] = QString::fromStdString(m.id);
        row["alias"] = QString::fromStdString(m.alias);
        row["path"] = QString::fromStdString(m.path);
        row["sizeMib"] = static_cast<qint64>(m.file_size_bytes / (1024ULL * 1024ULL));
        row["status"] = QString::fromStdString(models::model_status_to_string(m.status));
        mlist.push_back(row);
    }
    models_list_ = std::move(mlist);
    emit modelsChanged();

    if (auto mems = runtime_->list_memories(50); mems.ok()) {
        QVariantList list;
        for (const auto& r : mems.value()) {
            QVariantMap row;
            row["id"] = static_cast<qint64>(r.id);
            row["content"] = QString::fromStdString(r.content);
            row["tags"] = QString::fromStdString(r.tags);
            row["createdAt"] = QString::fromStdString(r.created_at);
            list.push_back(row);
        }
        memories_list_ = std::move(list);
        emit memoriesChanged();
    }
}

void BackendBridge::registerModel(const QString& path, const QString& alias) {
    if (!runtime_) return;
    auto res = runtime_->register_model(path.toStdString(), alias.toStdString());
    setStatus(res.ok() ? QString::fromStdString("Registered: " + res.value().id)
                       : QString::fromStdString(res.error().format()));
    refreshAll();
}

void BackendBridge::loadModel(const QString& idOrAlias) {
    if (!runtime_ || busy_.load()) return;
    busy_.store(true);
    emit busyChanged();
    setStatus("Loading model: " + idOrAlias + "...");
    joinWorker();

    const std::string target = idOrAlias.toStdString();
    worker_ = std::thread([this, target]() {
        auto s = runtime_->load_model(target);
        QMetaObject::invokeMethod(this, [this, s, target]() {
            busy_.store(false);
            emit busyChanged();
            setStatus(s.ok() ? QString::fromStdString("Loaded: " + target)
                             : QString::fromStdString(s.error().format()));
            refreshAll();
        }, Qt::QueuedConnection);
    });
}

void BackendBridge::unloadModel() {
    if (!runtime_ || busy_.load()) return;
    auto s = runtime_->unload_model();
    setStatus(s.ok() ? "Model unloaded." : QString::fromStdString(s.error().format()));
    refreshAll();
}

void BackendBridge::sendPrompt(const QString& prompt, int maxTokens, double temperature) {
    if (!runtime_ || busy_.load() || prompt.trimmed().isEmpty()) return;
    busy_.store(true);
    cancel_flag_.store(false);
    emit busyChanged();
    joinWorker();

    const std::string p = prompt.toStdString();
    worker_ = std::thread([this, p, maxTokens, temperature]() {
        inference::GenerationParams gp;
        gp.prompt = p;
        gp.max_tokens = static_cast<std::uint32_t>(maxTokens);
        gp.temperature = static_cast<float>(temperature);
        gp.on_token = [this](const std::string& piece) {
            const QString qpiece = QString::fromStdString(piece);
            QMetaObject::invokeMethod(this, [this, qpiece]() {
                emit tokenReceived(qpiece);
            }, Qt::QueuedConnection);
            return !cancel_flag_.load();
        };

        auto res = runtime_->generate(gp, cancel_flag_);
        QMetaObject::invokeMethod(this, [this, res]() {
            busy_.store(false);
            emit busyChanged();
            if (res.ok()) {
                const auto& r = res.value();
                const QString stats = QString("%1 tokens | %2 tok/s | stop=%3")
                                          .arg(r.generated_tokens)
                                          .arg(r.tokens_per_second, 0, 'f', 1)
                                          .arg(QString::fromStdString(r.stop_reason));
                emit generationFinished(stats, true, "");
            } else {
                emit generationFinished("", false, QString::fromStdString(res.error().format()));
            }
            refreshAll();
        }, Qt::QueuedConnection);
    });
}

void BackendBridge::stopGeneration() {
    cancel_flag_.store(true);
}

void BackendBridge::addMemory(const QString& content, const QString& tags) {
    if (!runtime_) return;
    auto res = runtime_->add_memory(content.toStdString(), tags.toStdString());
    setStatus(res.ok() ? QString("Saved memory #%1").arg(res.value())
                       : QString::fromStdString(res.error().format()));
    refreshAll();
}

void BackendBridge::searchMemories(const QString& query) {
    if (!runtime_) return;
    if (query.trimmed().isEmpty()) {
        refreshAll();
        return;
    }
    auto res = runtime_->search_memories(query.toStdString(), 20);
    if (!res.ok()) {
        setStatus(QString::fromStdString(res.error().format()));
        return;
    }
    QVariantList list;
    for (const auto& r : res.value()) {
        QVariantMap row;
        row["id"] = static_cast<qint64>(r.id);
        row["content"] = QString::fromStdString(r.content);
        row["tags"] = QString::fromStdString(r.tags);
        row["createdAt"] = QString::fromStdString(r.created_at);
        list.push_back(row);
    }
    memories_list_ = std::move(list);
    emit memoriesChanged();
    setStatus(QString("Found %1 matching memory record(s).").arg(memories_list_.size()));
}

void BackendBridge::deleteMemory(qint64 id) {
    if (!runtime_) return;
    auto s = runtime_->delete_memory(id);
    setStatus(s.ok() ? QString("Deleted memory #%1").arg(id)
                       : QString::fromStdString(s.error().format()));
    refreshAll();
}

void BackendBridge::recommendSchedule(const QString& modelIdOrPath, int contextLength) {
    if (!runtime_) return;
    auto res = runtime_->recommend_schedule(
        modelIdOrPath.toStdString(),
        contextLength > 0 ? std::optional<std::uint32_t>(static_cast<std::uint32_t>(contextLength))
                          : std::nullopt);
    scheduler_output_ = res.ok()
                            ? QString::fromStdString(scheduler::ResourceScheduler::format_decision(res.value()))
                            : QString::fromStdString(res.error().format());
    emit schedulerOutputChanged();
}

void BackendBridge::applySettings(bool preferGpu, int maxVramMib, int defaultContextLength) {
    if (!runtime_) return;
    auto cfg = runtime_->config();
    cfg.inference.prefer_gpu = preferGpu;
    cfg.memory.max_vram_mb = static_cast<std::uint64_t>(maxVramMib);
    cfg.inference.default_context_length = static_cast<std::uint32_t>(defaultContextLength);
    auto s = runtime_->update_config(cfg);
    setStatus(s.ok() ? "Settings saved." : QString::fromStdString(s.error().format()));
    emit settingsChanged();
    refreshAll();
}

}  // namespace axios::gui
