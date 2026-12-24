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
#include <QJSValue>
#include <QObject>
#include <QEvent>
#include <QMetaMethod>
#include <QPointer>
#include <QTimerEvent>
#include <pthread.h>
#include <unistd.h>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <ctime>
#include <atomic>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/time.h>
#include <private/qobject_p.h>

/* Qt 5.3.2's QObjectPrivate declares this vector only in its private source.
 * The layout below is the matching Qt 5.3.2 definition used by Wampy to walk
 * QObject's connection lists. We only read it on the Qt main thread. */
class QObjectConnectionListVector : public QVector<QObjectPrivate::ConnectionList> {
public:
    bool orphaned;
    bool dirty;
    int inUse;
    QObjectPrivate::ConnectionList allsignals;
    QObjectConnectionListVector()
        : QVector<QObjectPrivate::ConnectionList>(), orphaned(false),
          dirty(false), inUse(0) {}
    QObjectPrivate::ConnectionList &operator[](int at) {
        if (at < 0)
            return allsignals;
        return QVector<QObjectPrivate::ConnectionList>::operator[](at);
    }
};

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
const char *const kPowerSyncOff = "/data/player-bridge-guard/power-sync-off";
const char *const kBridgeSocket = "/tmp/zx300-walkman-player.sock";

int gTriggerEvent = QEvent::None;
QObject *gReceiver = nullptr;

/* The Sony bridge takes over PlayerService at the low level. The stock audio
 * source therefore never learns that the cloud track is playing, and PowerSave
 * still suspends the player ten seconds after display-off. This helper mirrors
 * the bridge's actual cloud play/pause state into the stock AudioSourceMgr.
 * The disable marker is only for staged verification and emergency rollback. */
QPointer<QObject> gBpcItem;
QPointer<QObject> gBpc;
QPointer<QObject> gAudioSource;
std::atomic<int> gPowerDesired(-1);
std::atomic<bool> gPowerCloudSeen(false);
int gPowerApplied = -1;
bool gPowerFoundLogged = false;
time_t gPowerMissingLogged = 0;
bool gPowerDisabledLogged = false;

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

static QObject *findBpcItemByTree()
{
    const QWindowList windows = QGuiApplication::allWindows();
    for (int i = 0; i < windows.size(); ++i) {
        QWindow *window = windows.at(i);
        if (!window)
            continue;
        QObject *item = window->findChild<QObject*>(QStringLiteral("basicPlayerControls"));
        if (item)
            return item;
    }
    return nullptr;
}

static QObject *findBpcItemByQml()
{
    static const char *const script =
        "(function(){var q=[swipeItem],n=0;"
        "while(q.length&&n<50000){var p=q.shift();n++;if(!p)continue;"
        "if(String(p.objectName||'')=='basicPlayerControls')return p;"
        "var c=p.children||[];for(var i=0;i<c.length;i++)q.push(c[i]);}"
        "return null;})()";
    const QWindowList windows = QGuiApplication::allWindows();
    for (int i = 0; i < windows.size(); ++i) {
        QWindow *window = windows.at(i);
        QQmlContext *context = qmlContext(window);
        if (!window || !context || !usableWindow(window, context))
            continue;
        QQmlExpression expression(context, window, QString::fromLatin1(script));
        QVariant result = expression.evaluate();
        if (expression.hasError())
            continue;
        QObject *item = qvariant_cast<QObject*>(result);
        if (!item) {
            QJSValue value = result.value<QJSValue>();
            if (value.isQObject())
                item = value.toQObject();
        }
        if (item)
            return item;
    }
    return nullptr;
}

static QObject *findCppBasicPlayer(QObject *item)
{
    if (!item)
        return nullptr;
    if (!strcmp(item->metaObject()->className(), "dmpapp::BasicPlayerControls"))
        return item;
    QObjectPrivate *priv = QObjectPrivate::get(item);
    QObjectConnectionListVector *lists =
        reinterpret_cast<QObjectConnectionListVector*>(priv->connectionLists);
    if (!lists)
        return nullptr;
    for (int i = 0; i < lists->size(); ++i) {
        QObjectPrivate::ConnectionList &list = (*lists)[i];
        for (QObjectPrivate::Connection *c = list.first; c; c = c->next) {
            if (!c->receiver)
                continue;
            if (!strcmp(c->receiver->metaObject()->className(),
                        "dmpapp::BasicPlayerControls"))
                return c->receiver;
        }
    }
    return nullptr;
}

static QObject *findAudioSource(QObject *bpc)
{
    if (!bpc)
        return nullptr;
    for (QObjectPrivate::Connection *c = QObjectPrivate::get(bpc)->senders;
         c; c = c->next) {
        if (!c->sender)
            continue;
        if (!strcmp(c->sender->metaObject()->className(), "dmpapp::AudioSourceMgr"))
            return c->sender;
    }
    return nullptr;
}

static bool ensurePowerObjects()
{
    if (!gAudioSource.isNull())
        return true;
    if (gBpcItem.isNull()) {
        gBpcItem = findBpcItemByTree();
        if (gBpcItem.isNull())
            gBpcItem = findBpcItemByQml();
    }
    if (gBpcItem.isNull()) {
        time_t now = time(nullptr);
        if (now - gPowerMissingLogged >= 10) {
            gPowerMissingLogged = now;
            probeLog("power-sync waiting: no basicPlayerControls");
        }
        return false;
    }
    if (gBpc.isNull()) {
        gBpc = findCppBasicPlayer(gBpcItem.data());
        if (gBpc.isNull()) {
            time_t now = time(nullptr);
            if (now - gPowerMissingLogged >= 10) {
                gPowerMissingLogged = now;
                probeLog("power-sync waiting: no dmpapp::BasicPlayerControls");
            }
            return false;
        }
    }
    gAudioSource = findAudioSource(gBpc.data());
    if (gAudioSource.isNull()) {
        time_t now = time(nullptr);
        if (now - gPowerMissingLogged >= 10) {
            gPowerMissingLogged = now;
            probeLog("power-sync waiting: no dmpapp::AudioSourceMgr");
        }
        return false;
    }
    if (!gPowerFoundLogged) {
        gPowerFoundLogged = true;
        probeLog("power-sync objects found bpc=%s audio=%s",
                 gBpc->metaObject()->className(),
                 gAudioSource->metaObject()->className());
    }
    return true;
}

static bool invokeAudioState(int state)
{
    QObject *object = gAudioSource.data();
    if (!object)
        return false;
    const QMetaObject *mo = object->metaObject();
    for (int i = 0; i < mo->methodCount(); ++i) {
        QMetaMethod method = mo->method(i);
        if (method.methodType() != QMetaMethod::Slot)
            continue;
        if (method.name() != QByteArray("onNotifyCurrentPlayState"))
            continue;
        if (method.parameterCount() != 1)
            continue;
        QList<QByteArray> types = method.parameterTypes();
        if (types.size() != 1)
            continue;
        QByteArray type = types.at(0);
        int value = state;
        bool ok = method.invoke(object, Qt::DirectConnection,
                                QGenericArgument(type.constData(), &value));
        probeLog("power-sync invoke state=%d type=%s ok=%d",
                 state, type.constData(), ok ? 1 : 0);
        if (ok)
            return true;
        QByteArray alternate = type.contains("::")
            ? QByteArray("PlayState") : QByteArray("dmpapp::PlayState");
        bool ok2 = method.invoke(object, Qt::DirectConnection,
                                 QGenericArgument(alternate.constData(), &value));
        probeLog("power-sync invoke fallback type=%s ok=%d",
                 alternate.constData(), ok2 ? 1 : 0);
        return ok2;
    }
    probeLog("power-sync invoke failed: slot not found");
    return false;
}

static void powerSyncTick()
{
    int desired = gPowerDesired.load();
    if (desired < 0 || desired == gPowerApplied)
        return;
    if (!ensurePowerObjects())
        return;
    if (access(kPowerSyncOff, F_OK) == 0) {
        if (!gPowerDisabledLogged) {
            gPowerDisabledLogged = true;
            probeLog("power-sync disabled by %s", kPowerSyncOff);
        }
        return;
    }
    if (invokeAudioState(desired)) {
        gPowerApplied = desired;
        probeLog("power-sync applied state=%d", desired);
    }
}

static bool readBridgePower(bool *cloud, bool *paused)
{
    int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0)
        return false;
    struct timeval timeout = {0, 250000};
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);
    struct sockaddr_un address;
    ::memset(&address, 0, sizeof address);
    address.sun_family = AF_UNIX;
    ::strncpy(address.sun_path, kBridgeSocket, sizeof address.sun_path - 1);
    if (::connect(fd, reinterpret_cast<struct sockaddr*>(&address),
                  sizeof address) < 0) {
        ::close(fd);
        return false;
    }
    static const char request[] = "STATUS\n";
    if (::write(fd, request, sizeof(request) - 1)
        != static_cast<ssize_t>(sizeof(request) - 1)) {
        ::close(fd);
        return false;
    }
    char buffer[256];
    size_t used = 0;
    while (used + 1 < sizeof buffer) {
        ssize_t n = ::read(fd, buffer + used, sizeof buffer - 1 - used);
        if (n <= 0)
            break;
        used += static_cast<size_t>(n);
        buffer[used] = 0;
        if (::strchr(buffer, '\n'))
            break;
    }
    ::close(fd);
    if (!used)
        return false;
    char *cloudValue = ::strstr(buffer, "cloud=");
    char *pausedValue = ::strstr(buffer, "paused=");
    if (!cloudValue || !pausedValue)
        return false;
    *cloud = ::strtol(cloudValue + 6, nullptr, 10) != 0;
    *paused = ::strtol(pausedValue + 7, nullptr, 10) != 0;
    return true;
}

static void pollBridgePower()
{
    bool cloud = false, paused = false;
    if (!readBridgePower(&cloud, &paused))
        return;
    if (cloud) {
        gPowerCloudSeen.store(true);
        gPowerDesired.store(paused ? 2 : 1);
    } else if (gPowerCloudSeen.exchange(false)) {
        gPowerDesired.store(2);
    }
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

    void timerEvent(QTimerEvent *event) override
    {
        Q_UNUSED(event);
        powerSyncTick();
    }
};

void *probeWorker(void *)
{
    unsigned ticks = 0;
    for (;;) {
        if (access(kTrigger, F_OK) == 0 && gReceiver) {
            QCoreApplication::postEvent(gReceiver, new QEvent(
                    static_cast<QEvent::Type>(gTriggerEvent)));
            usleep(200000);
        } else {
            usleep(100000);
        }
        if (++ticks >= 5) {
            ticks = 0;
            pollBridgePower();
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
    gReceiver->startTimer(500);
    pthread_t thread;
    if (pthread_create(&thread, nullptr, probeWorker, nullptr) != 0) {
        probeLog("cannot start worker thread");
        return;
    }
    pthread_detach(thread);
}

} // namespace

Q_COREAPP_STARTUP_FUNCTION(remixProbeStartup)
