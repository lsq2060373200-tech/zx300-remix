/* SPDX-License-Identifier: MIT
 * Remix-owned QML injection probe for HgrmMediaPlayerApp.
 *
 * This replaces the Wampy libqeglfs probe. It is preloaded into the stock
 * Walkman application, waits for its QML window, and evaluates /tmp/js on
 * demand through a small filesystem trigger. It never patches libqeglfs.
 */
#include <QCoreApplication>
#include <QGuiApplication>
#include <QWindow>
#include <QQmlContext>
#include <QQmlExpression>
#include <QtQml>
#include <QFile>
#include <QByteArray>
#include <QString>
#include <QVariant>
#include <QObject>
#include <QEvent>
#include <pthread.h>
#include <unistd.h>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <ctime>

namespace {

/* Do not leak the preloads into child processes. HagoromoApp's native
 * StopBootAnimation execs /xbin/killall, and the player bridge cannot
 * resolve its Sony symbols in that child. The probe is loaded after both
 * preloads, so unsetting LD_PRELOAD here keeps later children clean. */
__attribute__((constructor)) static void clearPreloadedEnvironment()
{
    ::unsetenv("LD_PRELOAD");
}

const char *const kTrigger = "/tmp/zx300-qml-ipc/trigger";
const char *const kResult = "/tmp/zx300-qml-ipc/result";
const char *const kResultPart = "/tmp/zx300-qml-ipc/result.part";
const char *const kBody = "/tmp/js";
const char *const kLog = "/tmp/remix-qml-probe.log";

int gTriggerEvent = QEvent::None;
QObject *gReceiver = nullptr;

void probeLog(const char *fmt, ...)
{
    char message[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(message, sizeof(message), fmt, ap);
    va_end(ap);

    char stamp[32];
    time_t now = time(nullptr);
    struct tm tmv;
    localtime_r(&now, &tmv);
    strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &tmv);

    FILE *file = fopen(kLog, "a");
    if (file) {
        fprintf(file, "%s %s\n", stamp, message);
        fclose(file);
    }
    fprintf(stderr, "[remix-qml] %s\n", message);
}

void writeResult(const QString &value)
{
    unlink(kResultPart);
    FILE *file = fopen(kResultPart, "w");
    if (!file)
        return;
    QByteArray bytes = value.toUtf8();
    fwrite(bytes.constData(), 1, static_cast<size_t>(bytes.size()), file);
    fputc('\n', file);
    fclose(file);
    rename(kResultPart, kResult);
}

bool usableWindow(QWindow *window, QQmlContext *context)
{
    if (!window || !context)
        return false;
    QQmlExpression check(context, window, QStringLiteral("typeof swipeItem"));
    QVariant value = check.evaluate();
    if (check.hasError())
        return false;
    return value.toString() == QStringLiteral("object");
}

void handleTrigger()
{
    if (access(kTrigger, F_OK) != 0)
        return;
    unlink(kTrigger);

    QFile file(QString::fromLatin1(kBody));
    if (!file.open(QIODevice::ReadOnly)) {
        probeLog("cannot open %s", kBody);
        writeResult(QStringLiteral("ZX300_CLOUD_ERROR: cannot open /tmp/js"));
        return;
    }
    QByteArray body = file.readAll();
    file.close();
    if (body.isEmpty()) {
        probeLog("empty %s", kBody);
        writeResult(QStringLiteral("ZX300_CLOUD_ERROR: empty /tmp/js"));
        return;
    }

    const QString script = QString::fromUtf8(body.constData(), body.size());
    const QWindowList windows = QGuiApplication::allWindows();
    for (int i = 0; i < windows.size(); ++i) {
        QWindow *window = windows.at(i);
        QQmlContext *context = qmlContext(window);
        if (!context)
            continue;
        if (!usableWindow(window, context)) {
            probeLog("window %d has no swipeItem context", i);
            continue;
        }

        probeLog("evaluating window=%d bytes=%d", i, body.size());
        QQmlExpression expression(context, window, script);
        QVariant result = expression.evaluate();
        if (expression.hasError()) {
            const QString error = QStringLiteral("ZX300_CLOUD_ERROR: ")
                    + expression.error().toString();
            probeLog("js error: %s", qPrintable(expression.error().toString()));
            writeResult(error);
        } else {
            const QString value = result.toString();
            probeLog("js ok result=%s", qPrintable(value));
            writeResult(value);
        }
        return;
    }

    probeLog("no usable QML window/context (windows=%d)", windows.size());
    writeResult(QStringLiteral("ZX300_CLOUD_ERROR: no usable QML context"));
}

class ProbeReceiver final : public QObject
{
public:
    bool event(QEvent *event) override
    {
        if (event && event->type() == gTriggerEvent) {
            handleTrigger();
            return true;
        }
        return QObject::event(event);
    }
};

void *probeWorker(void *)
{
    for (;;) {
        if (access(kTrigger, F_OK) == 0 && gReceiver) {
            QCoreApplication::postEvent(gReceiver, new QEvent(
                    static_cast<QEvent::Type>(gTriggerEvent)));
            usleep(200000);
        } else {
            usleep(100000);
        }
    }
    return nullptr;
}

void remixProbeStartup()
{
    probeLog("QCoreApplication startup");
    gTriggerEvent = QEvent::registerEventType();
    if (gTriggerEvent < 0) {
        probeLog("cannot register trigger event");
        return;
    }
    gReceiver = new ProbeReceiver();
    pthread_t thread;
    if (pthread_create(&thread, nullptr, probeWorker, nullptr) != 0) {
        probeLog("cannot start worker thread");
        return;
    }
    pthread_detach(thread);
}

} // namespace

Q_COREAPP_STARTUP_FUNCTION(remixProbeStartup)
