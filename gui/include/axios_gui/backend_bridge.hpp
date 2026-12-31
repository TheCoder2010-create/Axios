#pragma once

#include "axios/core/runtime_api.hpp"

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <memory>
#include <thread>

namespace axios::gui {

class BackendBridge : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString versionBanner READ versionBanner CONSTANT)
    Q_PROPERTY(QString cpuName READ cpuName NOTIFY telemetryChanged)
    Q_PROPERTY(double cpuUsagePct READ cpuUsagePct NOTIFY telemetryChanged)
    Q_PROPERTY(QString gpuName READ gpuName NOTIFY telemetryChanged)
    Q_PROPERTY(bool gpuAvailable READ gpuAvailable NOTIFY telemetryChanged)
    Q_PROPERTY(double vramUsedMib READ vramUsedMib NOTIFY telemetryChanged)
    Q_PROPERTY(double vramTotalMib READ vramTotalMib NOTIFY telemetryChanged)
    Q_PROPERTY(int gpuUtilPct READ gpuUtilPct NOTIFY telemetryChanged)
    Q_PROPERTY(int gpuTempC READ gpuTempC NOTIFY telemetryChanged)
    Q_PROPERTY(double ramUsedMib READ ramUsedMib NOTIFY telemetryChanged)
    Q_PROPERTY(double ramTotalMib READ ramTotalMib NOTIFY telemetryChanged)
    Q_PROPERTY(QString vramPressure READ vramPressure NOTIFY telemetryChanged)
    Q_PROPERTY(QString ramPressure READ ramPressure NOTIFY telemetryChanged)
    Q_PROPERTY(QString activeModelId READ activeModelId NOTIFY modelsChanged)
    Q_PROPERTY(QString inferenceStatus READ inferenceStatus NOTIFY telemetryChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QVariantList modelsList READ modelsList NOTIFY modelsChanged)
    Q_PROPERTY(QVariantList memoriesList READ memoriesList NOTIFY memoriesChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)
    Q_PROPERTY(QString schedulerOutput READ schedulerOutput NOTIFY schedulerOutputChanged)
    Q_PROPERTY(bool preferGpu READ preferGpu NOTIFY settingsChanged)
    Q_PROPERTY(int maxVramMib READ maxVramMib NOTIFY settingsChanged)
    Q_PROPERTY(int defaultContextLength READ defaultContextLength NOTIFY settingsChanged)

public:
    explicit BackendBridge(std::unique_ptr<core::IRuntimeService> runtime,
                           QObject* parent = nullptr);
    ~BackendBridge() override;

    QString versionBanner() const;
    QString cpuName() const { return cpu_name_; }
    double cpuUsagePct() const { return cpu_usage_pct_; }
    QString gpuName() const { return gpu_name_; }
    bool gpuAvailable() const { return gpu_available_; }
    double vramUsedMib() const { return vram_used_mib_; }
    double vramTotalMib() const { return vram_total_mib_; }
    int gpuUtilPct() const { return gpu_util_pct_; }
    int gpuTempC() const { return gpu_temp_c_; }
    double ramUsedMib() const { return ram_used_mib_; }
    double ramTotalMib() const { return ram_total_mib_; }
    QString vramPressure() const { return vram_pressure_; }
    QString ramPressure() const { return ram_pressure_; }
    QString activeModelId() const { return active_model_id_; }
    QString inferenceStatus() const { return inference_status_; }
    bool busy() const { return busy_.load(); }
    QVariantList modelsList() const { return models_list_; }
    QVariantList memoriesList() const { return memories_list_; }
    QString statusMessage() const { return status_message_; }
    QString schedulerOutput() const { return scheduler_output_; }
    bool preferGpu() const;
    int maxVramMib() const;
    int defaultContextLength() const;

    Q_INVOKABLE void refreshAll();
    Q_INVOKABLE void registerModel(const QString& path, const QString& alias);
    Q_INVOKABLE void loadModel(const QString& idOrAlias);
    Q_INVOKABLE void unloadModel();
    Q_INVOKABLE void sendPrompt(const QString& prompt, int maxTokens = 256, double temperature = 0.7);
    Q_INVOKABLE void stopGeneration();
    Q_INVOKABLE void addMemory(const QString& content, const QString& tags);
    Q_INVOKABLE void searchMemories(const QString& query);
    Q_INVOKABLE void deleteMemory(qint64 id);
    Q_INVOKABLE void recommendSchedule(const QString& modelIdOrPath, int contextLength);
    Q_INVOKABLE void applySettings(bool preferGpu, int maxVramMib, int defaultContextLength);

signals:
    void telemetryChanged();
    void modelsChanged();
    void memoriesChanged();
    void busyChanged();
    void statusMessageChanged();
    void schedulerOutputChanged();
    void settingsChanged();
    void tokenReceived(const QString& tokenPiece);
    void generationFinished(const QString& statsLine, bool ok, const QString& errorText);

private:
    void joinWorker();
    void setStatus(const QString& msg);

    std::unique_ptr<core::IRuntimeService> runtime_;
    QTimer poll_timer_;

    std::atomic<bool> busy_{false};
    std::atomic<bool> cancel_flag_{false};
    std::thread worker_;

    QString cpu_name_ = "Detecting...";
    double cpu_usage_pct_ = 0.0;
    QString gpu_name_ = "Unavailable";
    bool gpu_available_ = false;
    double vram_used_mib_ = 0.0;
    double vram_total_mib_ = 0.0;
    int gpu_util_pct_ = 0;
    int gpu_temp_c_ = 0;
    double ram_used_mib_ = 0.0;
    double ram_total_mib_ = 0.0;
    QString vram_pressure_ = "normal";
    QString ram_pressure_ = "normal";
    QString active_model_id_;
    QString inference_status_ = "idle";
    QVariantList models_list_;
    QVariantList memories_list_;
    QString status_message_;
    QString scheduler_output_;
};

}  // namespace axios::gui
