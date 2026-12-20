#include "TaskbarSettings.h"
#include "core/taskbar/TrayOrder.h"
#include "core/taskbar/ComponentRegistry.h"
#include "core/taskbar/ResumeBudget.h"
#include "platform/windows/TaskbarState.h"
#include "platform/windows/TaskbarModuleSession.h"
#include "platform/windows/TaskbarRuntime.h"
#include <QTimer>
#include <QScopedValueRollback>
#include <QSettings>
#include <QGuiApplication>
#include <QScreen>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QSet>
#include <QRegularExpression>
#include <QDir>
#include <QDebug>
#include <algorithm>
#include <QThread>
#include <QElapsedTimer>
#include <QCoreApplication>
#include <QEventLoop>
#include <chrono>
#include <windows.h>
#include <shellapi.h>

namespace {
bool legacyComponentConfiguration(const QVariantMap& configuration);
bool validDraft(const QVariantMap& draft);
QVariantMap readConfirmedComponents(QSettings& settings) {
    QVariantMap result;
    if(settings.contains("confirmedComponentsV2")) {
        const auto bytes=settings.value("confirmedComponentsV2").toByteArray();
        if(bytes.size()>65536)return {};
        const auto object=QJsonDocument::fromJson(bytes).object();
        if(object.size()>16)return {};
        for(auto i=object.begin();i!=object.end();++i) {
            const auto value=i.value().toObject().toVariantMap();
            if(i.key().isEmpty() || i.key().size()>256 || !validDraft(value))return {};
            result.insert(i.key(),value);
        }
    } else {
        const auto old=settings.value("confirmedComponentV1").toMap();
        const auto id=old["monitor"].toString();const auto value=old["configuration"].toMap();
        if(!id.isEmpty() && id.size()<=256 && validDraft(value))result.insert(id,value);
    }
    return result;
}
bool setResumeAtLogin(bool enabled) {
    return Nashella::platform::TaskbarRuntime::setLoginResume(enabled);
}
QJsonObject appearanceProfiles(QSettings& settings) {
    const auto bytes = settings.value("appearanceProfilesV1").toByteArray();
    if (bytes.size() > 65536) return {};
    const auto value = QJsonDocument::fromJson(bytes).object();
    return value.size() <= 16 ? value : QJsonObject{};
}
QJsonObject legacyAppearance(QSettings& settings) {
    QJsonObject value;
    for (const auto key : {"edge", "detached", "transparency", "widthPercent", "thickness", "islands"})
        if (settings.contains(key)) value.insert(key, QJsonValue::fromVariant(settings.value(key)));
    return value;
}
bool validAppearance(const QJsonObject& value) {
    const auto edge = value["edge"].toString();
    const int width = value["widthPercent"].toVariant().toInt(), thickness = value["thickness"].toVariant().toInt();
    const int alpha = value["transparency"].toVariant().toInt();
    return (edge == "bottom" || edge == "top" || edge == "left" || edge == "right") && width >= 40 && width <= 100
        && thickness >= 48 && thickness <= 96 && alpha >= 0 && alpha <= 100;
}
// A saved profile may come from a Windows build where the private XAML adapter
// was available. Detached panels, width and UIA-derived islands work on unknown
// builds through native window geometry/regions; vertical edges and a
// non-standard thickness still need the verified XAML root.
static QString monitorId(const QScreen* screen) {
    if (!screen) return {};
    const auto g = screen->geometry();
    return QString("%1|%2|%3|%4|%5").arg(screen->name()).arg(g.x()).arg(g.y()).arg(g.width()).arg(g.height());
}

void adaptToInstalledBuild(QString& edge, bool& detached, bool& islands, int& width, int& thickness) {
    using Nashella::platform::TaskbarModuleSession;
    if (!TaskbarModuleSession::available()) {
        edge = "bottom"; detached = false; islands = false; width = 100; thickness = 48; return;
    }
    const bool layout = TaskbarModuleSession::layoutAvailable();
    if (!layout && (edge == "left" || edge == "right")) edge = "bottom";
    if (islands) detached = true;
    if (!detached) { width = 100; thickness = 48; }
}

bool changeHide(bool enabled) {
    if (!Nashella::platform::requestTaskbarAutoHide(enabled)) return false;
    QElapsedTimer timer; timer.start();
    while (timer.elapsed() < 1500) {
        const auto cur = Nashella::platform::taskbarAutoHide();
        if (cur && *cur == enabled) return true;
        QThread::msleep(50);
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 10);
    }
    const auto cur = Nashella::platform::taskbarAutoHide();
    return cur && *cur == enabled;
}
}

TaskbarSettings::TaskbarSettings(QObject* parent) : QObject(parent) {
    available_ = Nashella::platform::taskbarAutoHide().has_value();
    const auto h = Nashella::platform::taskbarAutoHide();
    autoHide_ = h ? *h : false;
    edge_ = "bottom";
    resumeAtLogin_ = true;
}

TaskbarSettings::~TaskbarSettings() = default;

QVariantList TaskbarSettings::appearanceMonitors() const {
    return Nashella::platform::TaskbarRuntime::monitors();
}

void TaskbarSettings::selectAppearanceMonitor(const QString& id) {
    // Global settings mode: monitor selection removed from UI; keep API no-op-safe.
    Q_UNUSED(id);
}

void TaskbarSettings::armStableResume() {
    const quint64 epoch = ++resumeEpoch_;
    QTimer::singleShot(4000, this, [this, epoch] {
        if (epoch != resumeEpoch_ || !restored_) return;
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, "NashellaShell", "Taskbar");
        if (!settings.value("resumeAppearance", false).toBool() && confirmedComponents_.isEmpty()) return;
        (void)::setResumeAtLogin(true);
    });
}

void TaskbarSettings::applyAutoHide(bool enabled) {
    if (pending_ || applying_ || appearanceTransaction_) return;
    apply(edge_, detached_, transparency_, enabled, widthPercent_, thickness_, islands_);
}

bool TaskbarSettings::restoreSavedAppearance(bool freshSession) {
    Q_UNUSED(freshSession);
    return restoreSavedAppearanceImpl(freshSession);
}

bool TaskbarSettings::restoreSavedAppearanceImpl(bool freshSession) {
    Q_UNUSED(freshSession);
    if (pending_ || applying_ || appearanceTransaction_) return false;
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, "NashellaShell", "Taskbar");
    confirmedComponents_ = readConfirmedComponents(settings);
    auto profiles = appearanceProfiles(settings);
    const auto legacy = legacyAppearance(settings);
    const auto mons = appearanceMonitors();
    if (profiles.isEmpty() && validAppearance(legacy)) {
        for (const auto& e : mons) profiles.insert(e.toMap()["id"].toString(), legacy);
    }
    const QString primaryId = [&]{
        for (const auto& e : mons) if (e.toMap()["primary"].toBool()) return e.toMap()["id"].toString();
        return mons.isEmpty() ? QString() : mons.first().toMap()["id"].toString();
    }();
    QJsonObject source;
    if (!primaryId.isEmpty() && profiles.contains(primaryId) && validAppearance(profiles.value(primaryId).toObject())) source = profiles.value(primaryId).toObject();
    else {
        for (auto it = profiles.begin(); it != profiles.end(); ++it) if (validAppearance(it.value().toObject())) { source = it.value().toObject(); break; }
    }
    if (!source.isEmpty()) {
        QString edge = source["edge"].toString("bottom");
        bool detached = source["detached"].toBool(false);
        bool islands = source["islands"].toBool(false);
        int transparency = qBound(0, source["transparency"].toInt(35), 100);
        int widthPercent = qBound(40, source["widthPercent"].toInt(100), 100);
        int thickness = qBound(48, source["thickness"].toInt(48), 96);
        adaptToInstalledBuild(edge, detached, islands, widthPercent, thickness);
        const bool autoHide = settings.value("autoHide", false).toBool();
        // Apply globally (no monitor selector).
        apply(edge, detached, transparency, autoHide, widthPercent, thickness, islands);
    } else {
        (void)replayConfirmedComponents();
    }
    if (restored_ || !confirmedComponents_.isEmpty()) armStableResume();
    return restored_ || !confirmedComponents_.isEmpty();
}

void TaskbarSettings::apply(const QString& edge, bool detached, int transparency, bool autoHide, int widthPercent, int thickness, bool islands) {
    if (pending_ || applying_ || appearanceTransaction_) return;
    applying_ = true;
    emit changed();
    struct FinishGuard { TaskbarSettings* self; ~FinishGuard(){ if(self->applying_){ self->applying_=false; emit self->changed(); } } } finish{this};

    if (islands) detached = true;
    if (!detached) { widthPercent = 100; thickness = 48; }
    if (!available_) { status_ = QStringLiteral("Windows taskbar is unavailable."); applying_ = false; emit changed(); return; }
    if (!Nashella::platform::TaskbarModuleSession::available() && (detached || islands || widthPercent != 100 || thickness != 48 || edge != "bottom")) {
        status_ = QStringLiteral("This Windows build does not support the selected taskbar style."); applying_ = false; emit changed(); return;
    }
    if ((edge == "left" || edge == "right") && !Nashella::platform::TaskbarModuleSession::layoutAvailable()) {
        status_ = QStringLiteral("Vertical taskbar position is not supported on this Windows build."); applying_ = false; emit changed(); return;
    }

    QSettings settings(QSettings::IniFormat, QSettings::UserScope, "NashellaShell", "Taskbar");
    const QStringList keys{"appearanceProfilesV1","edge","detached","transparency","widthPercent","thickness","islands","autoHide","resumeAppearance"};
    QVariantMap previous;
    for (const auto& key : keys) if (settings.contains(key)) previous.insert(key, settings.value(key));
    auto profiles = appearanceProfiles(settings);
    const bool hadAppearance = restored_;

    auto refuse = [&](const QString& message) {
        for (const auto& key : keys) if (previous.contains(key)) settings.setValue(key, previous[key]); else settings.remove(key);
        settings.sync();
        status_ = message;
        applying_ = false;
        emit changed();
    };

    appearanceTransaction_ = true;
    QScopedValueRollback<bool> tx(appearanceTransaction_, true);
    QString error;
    const auto oldHide = Nashella::platform::taskbarAutoHide();
    bool hideTouched = false;

    const auto mons = appearanceMonitors();
    if (mons.isEmpty()) { refuse(QStringLiteral("Taskbar monitor not found.")); return; }

    if (autoHide && !activeComponents_.isEmpty()) { refuse(QStringLiteral("Auto-hide is incompatible with custom taskbar components.")); return; }

    const auto restore = [&]() {
        QString rollback;
        if (!hadAppearance) {
            (void)appearance_.restore(rollback);
            (void)replayConfirmedComponents();
        } else {
            if (!previous.isEmpty()) {
                const auto pe = previous.value("edge", edge_).toString();
                const bool pd = previous.value("detached", detached_).toBool();
                const int pt = previous.value("transparency", transparency_).toInt();
                const int pw = previous.value("widthPercent", widthPercent_).toInt();
                const int pth = previous.value("thickness", thickness_).toInt();
                const bool pi = previous.value("islands", islands_).toBool();
                (void)appearance_.apply(pe, pd, pt, pw, pth, pi, rollback);
            }
            if (hideTouched && oldHide) (void)Nashella::platform::requestTaskbarAutoHide(*oldHide);
            (void)replayConfirmedComponents();
        }
        for (const auto& key : keys) if (previous.contains(key)) settings.setValue(key, previous[key]); else settings.remove(key);
        settings.sync();
    };

    if (oldHide && *oldHide != autoHide) {
        hideTouched = true;
        if (!changeHide(autoHide)) { restore(); refuse(QStringLiteral("Windows did not confirm auto-hide change.")); return; }
    }

    // Global settings: apply the same style to all monitors/taskbars.
    if (!appearance_.apply(edge, detached, transparency, widthPercent, thickness, islands, error)) { restore(); refuse(error); return; }

    const QJsonObject value{{"edge",edge},{"detached",detached},{"transparency",transparency},
        {"widthPercent",widthPercent},{"thickness",thickness},{"islands",islands}};
    for (const auto& entry : mons) profiles[entry.toMap()["id"].toString()] = value;
    settings.setValue("appearanceProfilesV1", QJsonDocument(profiles).toJson(QJsonDocument::Compact));
    for (auto it = value.begin(); it != value.end(); ++it) settings.setValue(it.key(), it.value().toVariant());
    settings.setValue("autoHide", autoHide);
    settings.setValue("resumeAppearance", true);
    settings.setValue("resumeComponents", settings.value("resumeComponents", false).toBool() || !confirmedComponents_.isEmpty());
    settings.sync();
    if (settings.status() != QSettings::NoError) { restore(); refuse(QStringLiteral("Failed to save settings.")); return; }

    edge_ = edge; detached_ = detached; transparency_ = transparency; widthPercent_ = widthPercent; thickness_ = thickness; islands_ = islands; autoHide_ = autoHide;
    restored_ = true;
    status_.clear();
    armStableResume();
    applying_ = false;
    emit changed();
}

bool TaskbarSettings::widthAvailable() const { return Nashella::platform::TaskbarModuleSession::available(); }
bool TaskbarSettings::sidesAvailable() const { return Nashella::platform::TaskbarModuleSession::layoutAvailable(); }
bool TaskbarSettings::islandsAvailable() const { return Nashella::platform::TaskbarModuleSession::available(); }
bool TaskbarSettings::thicknessAvailable() const { return Nashella::platform::TaskbarModuleSession::available(); }
void TaskbarSettings::resetAppearance() {
    if (pending_ || applying_ || appearanceTransaction_) return;
    if (!resetComponentLayout()) return;
    QString error;
    if (appearance_.restore(error)) {
        restored_ = false;
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, "NashellaShell", "Taskbar");
        settings.setValue("resumeAppearance", false);
        settings.sync();
        const bool disabled = ::setResumeAtLogin(false);
        status_ = settings.status() == QSettings::NoError && disabled
            ? QStringLiteral("Макет сохранён; потребуется повторное применение после перезапуска.")
            : QStringLiteral("Автозапуск отключён, но сохранить состояние не удалось.");
    } else status_ = error;
    emit changed();
}

QVariantList TaskbarSettings::layoutMonitors() const {
    return Nashella::platform::TaskbarRuntime::monitors();
}

bool TaskbarSettings::resetComponentLayout() {
    if(appearanceTransaction_)return false;
    const auto owned=appearanceComponents_;
    bool ok=true;
    for(const auto& monitor:owned)if(!resetNativeComponents(monitor))ok=false;
    QString error;if(!componentSession_.stop(error)){status_=error;ok=false;}
    if(!ok){emit changed();return false;}
    activeComponents_.clear();confirmedComponents_.clear();appearanceComponents_.clear();legacyTrayComponents_.clear();
    activeComponentConfiguration_.clear();activeComponentMonitor_.clear();
    ok=persistConfirmedComponents();
    status_=ok?QStringLiteral("Настройки панели сброшены."):QStringLiteral("Не удалось сбросить настройки панели.");
    emit changed();return ok;
}
bool TaskbarSettings::placeTaskViewAfterWidgets(const QString& monitor, int gap) {
    bool primary = false;
    for (const auto& entry : layoutMonitors()) if (entry.toMap()["id"].toString() == monitor) primary = entry.toMap()["primary"].toBool();
    if (pending_ || !primary) { status_ = QStringLiteral("Команда доступна только для основной панели задач."); emit changed(); return false; }
    QString error;
    // Existing styling owns its own recovery session. Do not replace it implicitly.
    const bool ok = componentSession_.positionTaskView(gap, error, true);
    status_ = ok ? QStringLiteral("Команда для кнопки Task View применена. Может потребоваться перезапуск Explorer.") : error;
    emit changed(); return ok;
}

namespace {
QJsonObject readDrafts(QSettings& settings) {
    const auto bytes=settings.value("componentDraftsV1").toByteArray();
    if (bytes.size()>65536) return {};
    const auto document=QJsonDocument::fromJson(bytes);
    return document.isObject() ? document.object() : QJsonObject{};
}
bool validDraft(const QVariantMap& draft) {
    const auto value=QJsonObject::fromVariantMap(draft);
    if (value.size()!=6 || value.value("version").toInt()!=1) return false;
    const auto gap=value.value("gap");
    if (!gap.isDouble() || gap.toDouble()!=gap.toInt(-1) || gap.toInt()<0 || gap.toInt()>96) return false;
    QSet<QString> ids;
    static const QRegularExpression idPattern(QStringLiteral("^[a-z][a-z0-9_-]{0,47}$"));
    for (const auto zone : {"available","left","center","right"}) {
        if (!value.value(zone).isArray()) return false;
        for (const auto entry : value.value(zone).toArray()) {
            const auto id=entry.toString();
            if (!entry.isString() || !idPattern.match(id).hasMatch() || ids.contains(id) || ids.size()>=64) return false;
            ids.insert(id);
        }
    }
    return !ids.isEmpty(); // QML additionally validates against the current component catalogue.
}
}
QVariantMap TaskbarSettings::componentDraft(const QString& monitor) const {
    if (monitor.isEmpty() || monitor.size()>256) return {};
    QSettings settings(QSettings::IniFormat,QSettings::UserScope,"NashellaShell","Taskbar");
    const auto all = readDrafts(settings);
    auto draft = all.value(monitor).toObject().toVariantMap();
    // Preserve old QScreen-keyed drafts, without ever treating them as confirmed.
    if (draft.isEmpty()) {
        QString label;
        for (const auto& entry : layoutMonitors()) if (entry.toMap()["id"].toString() == monitor) label = entry.toMap()["label"].toString();
        int matches = 0;
        for (const auto screen : QGuiApplication::screens()) if (screen->name() == label) ++matches;
        if (matches == 1) for (const auto screen : QGuiApplication::screens()) if (screen->name() == label) draft = all.value(::monitorId(screen)).toObject().toVariantMap();
    }
    return validDraft(draft) ? draft : QVariantMap{};
}
bool TaskbarSettings::saveComponentDraft(const QString& monitor, const QVariantMap& draft) {
    if (monitor.isEmpty() || monitor.size()>256 || !validDraft(draft)) return false;
    QSettings settings(QSettings::IniFormat,QSettings::UserScope,"NashellaShell","Taskbar");
    auto all=readDrafts(settings);
    if (!all.contains(monitor) && all.size()>=16) return false;
    all.insert(monitor,QJsonObject::fromVariantMap(draft));
    const auto bytes=QJsonDocument(all).toJson(QJsonDocument::Compact);
    if (bytes.size()>65536) return false;
    settings.setValue("componentDraftsV1",bytes); settings.sync();
    return settings.status()==QSettings::NoError;
}

namespace {
// Native groups retain their original objects. Quick Settings is indivisible
// and Show Desktop remains at the physical edge.
std::optional<unsigned> componentTrayOrder(const QJsonArray& right) {
    if(right.size()!=6 || right.last()!=QStringLiteral("desktop"))return {};
    Nashella::taskbar::TrayOrder order{};unsigned count=0;
    for(qsizetype i=0;i<right.size()-1;++i) {
        if(count>=order.size())return {};
        const auto id=right[i].toString();
        if(id=="overflow")order[count++]=0;
        else if(id=="input")order[count++]=1;
        else if(id=="clock")order[count++]=3;
        else if(id=="network" && i+1<right.size()-1 && right[i+1]==QStringLiteral("volume")){order[count++]=2;++i;}
        else return {};
    }
    return count==4 ? Nashella::taskbar::trayOrderCode(order) : std::nullopt;
}
bool legacyComponentConfiguration(const QVariantMap& configuration) {
    if (!validDraft(configuration)) return false;
    const auto value = QJsonObject::fromVariantMap(configuration);
    const auto expected = QJsonDocument::fromJson(R"({
        "left":["widgets","taskview"],
        "center":["start","search","apps"],
        "right":["overflow","input","network","volume","clock","desktop"],
        "available":["trayapps","appoverflow","power","pen","keyboard","touchpad","emoji","studio","microphone","callmute","privacy","notifications","eject","vpn","chat","copilot","systemtray","remote"]
    })").object();
    if(value.value("available")!=expected.value("available"))return false;
    const bool taskViewLeft=value.value("left")==expected.value("left") && value.value("center")==expected.value("center");
    const bool taskViewDefault=value.value("left")==QJsonArray{"widgets"} && value.value("center")==QJsonArray{"start","search","taskview","apps"};
    return (taskViewLeft || taskViewDefault) && componentTrayOrder(value.value("right").toArray()).has_value();
}
bool supportedComponentConfiguration(const QVariantMap& configuration) {
    if(!validDraft(configuration))return false;
    const auto value=QJsonObject::fromVariantMap(configuration);
    static const auto catalogue=QStringLiteral("widgets start search taskview apps overflow input network volume clock desktop trayapps appoverflow power pen keyboard touchpad emoji studio microphone callmute privacy notifications eject vpn chat copilot systemtray remote").split(' ');
    static const QSet<QString> supported{"widgets","start","search","taskview","apps","overflow","input","network","volume","clock","desktop","trayapps","systemtray"};
    QSet<QString> ids;unsigned active=0;
    for(const auto zone:{"available","left","center","right"}) {
        const auto entries=value[zone].toArray();
        for(qsizetype i=0;i<entries.size();++i) {
            const auto id=entries[i].toString();if(!catalogue.contains(id))return false;ids.insert(id);
            if(!strcmp(zone,"available"))continue;
            if(!supported.contains(id))return false;++active;
            if(id=="network" && (i+1>=entries.size() || entries[i+1]!=QStringLiteral("volume")))return false;
            if(id=="volume" && (!i || entries[i-1]!=QStringLiteral("network")))return false;
            if(id=="desktop" && (strcmp(zone,"right") || i!=entries.size()-1))return false;
        }
    }
    // A detected panel may expose more or fewer optional components than the
    // static inventory. Every id must still be known and every active id must
    // be natively supported, but the set no longer has to match one build.
    return active && !ids.isEmpty();
}
}
bool TaskbarSettings::persistConfirmedComponents() {
    QSettings settings(QSettings::IniFormat,QSettings::UserScope,"NashellaShell","Taskbar");
    const auto bytes=QJsonDocument(QJsonObject::fromVariantMap(confirmedComponents_)).toJson(QJsonDocument::Compact);
    if(confirmedComponents_.size()>16 || bytes.size()>65536)return false;
    // Keep the last-record v1 mirror for older builds; v2 is authoritative.
    settings.setValue("confirmedComponentsV2",bytes);
    settings.setValue("resumeComponents",!confirmedComponents_.isEmpty());
    if(confirmedComponents_.isEmpty())settings.remove("confirmedComponentV1");
    else {
        const auto id=confirmedComponents_.contains(activeComponentMonitor_)?activeComponentMonitor_:confirmedComponents_.firstKey();
        settings.setValue("confirmedComponentV1",QVariantMap{{"monitor",id},{"configuration",confirmedComponents_[id]}});
    }
    settings.sync();return settings.status()==QSettings::NoError;
}
bool TaskbarSettings::replayConfirmedComponents() {
    if(!sidesAvailable()) {
        // Discovery stays available on every Windows 11 build, but reordering
        // real XAML components requires the verified private adapter.
        if(!confirmedComponents_.isEmpty())
            status_=QStringLiteral("Сохранённый порядок компонентов не применён: для нативного размещения нужна проверенная сборка Windows.");
        restored_=appearance_.nativeSessionActive() || !activeComponents_.isEmpty();
        return true;
    }
    const auto records=confirmedComponents_;bool ok=true;QStringList unavailable;
    for(const auto& entry:layoutMonitors()) {
        const auto id=entry.toMap()["id"].toString();const auto configuration=records.value(id).toMap();
        if(!configuration.isEmpty() && !applyComponentConfiguration(id,configuration)) {
            if(appearance_.nativeSessionActive())unavailable.append(entry.toMap()["label"].toString());
            else ok=false;
        }
    }
    restored_=appearance_.nativeSessionActive() || !activeComponents_.isEmpty();
    if(!unavailable.isEmpty())status_=QStringLiteral("Оформление восстановлено. Сохранённый порядок временно несовместим с режимом панели: ")+unavailable.join(", ");
    return ok && unavailable.isEmpty();
}
QStringList TaskbarSettings::componentIds(const QString& monitor,bool refresh) {
    QString device;bool primary=false;
    for(const auto& entry:layoutMonitors())if(entry.toMap()["id"].toString()==monitor){device=entry.toMap()["device"].toString();primary=entry.toMap()["primary"].toBool();}
    if(device.isEmpty())return {};
    if(refresh || !componentCatalogue_.contains(device)) {
        QHash<QString,QStringList> retainedHidden;
        for(const auto& entry:layoutMonitors()) {
            const auto current=entry.toMap();
            for(const auto& value:confirmedComponents_.value(current["id"].toString()).toMap()["available"].toList()) {
                auto id=value.toString();if(id=="volume")continue;if(id=="network")id="quicksettings";
                if(Nashella::taskbar::componentFromId(id.toStdWString())!=Nashella::taskbar::Component::Unknown)
                    retainedHidden[current["device"].toString()].append(id);
            }
        }
        QString error;const auto snapshot=Nashella::platform::TaskbarModuleSession::discoverComponents(error,retainedHidden);
        if(snapshot.isEmpty()){status_=error;return {};}
        componentCatalogue_=snapshot;
    }
    auto ids=componentCatalogue_.value(device);
    // Secondary Show Desktop is a noninteractive edge stack on the verified
    // build. Preserve its native slot, never advertise a draggable substitute.
    if(!primary)ids.removeAll("desktop");
    return ids;
}
bool TaskbarSettings::applyNativeComponents(const QString& monitor,const QVariantMap& configuration) {
    bool primary=false;QString device;
    for(const auto& entry:layoutMonitors())if(entry.toMap()["id"].toString()==monitor){primary=entry.toMap()["primary"].toBool();device=entry.toMap()["device"].toString();}
    if(pending_ || device.isEmpty()){status_=QStringLiteral("Монитор недоступен или выполняется другое изменение.");return false;}
    QByteArray command="slots "+device.toLatin1()+' '+QByteArray::number(configuration["gap"].toInt());
    int zoneIndex=0;unsigned count=0;
    for(const auto zone:{"left","center","right"}) {
        for(const auto& entry:configuration[zone].toList()) {
            auto id=entry.toString();if(id=="volume" || (!primary && id=="desktop"))continue;if(id=="network")id="quicksettings";
            command+=' '+id.toLatin1()+':'+QByteArray::number(zoneIndex);++count;
        }
        ++zoneIndex;
    }
    const auto detected=componentIds(monitor);
    for(const auto& entry:configuration["available"].toList()) {
        auto id=entry.toString();
        if(!detected.contains(id) || id=="desktop" || id=="volume")continue;
        if(id=="network")id="quicksettings";
        if(Nashella::taskbar::componentFromId(id.toStdWString())==Nashella::taskbar::Component::Unknown)continue;
        command+=' '+id.toLatin1()+":3";++count;
    }
    if(!count){status_=QStringLiteral("Нет доступных исходных компонентов для переноса.");return false;}
    command+='\n';QString error;
    bool ok=appearance_.nativeSessionActive()?appearance_.placeComponents(command,device,error):componentSession_.placeComponents(command,device,error);
    legacyTrayComponents_.remove(monitor);
    // Preserve the existing four-group adapter for styled primary taskbars.
    // Its edit is scoped to this HWND and cannot reset another monitor.
    if(!ok && primary && appearance_.nativeSessionActive() && legacyComponentConfiguration(configuration) && !configuration["left"].toStringList().contains("taskview")) {
        const auto order=componentTrayOrder(QJsonArray::fromVariantList(configuration["right"].toList()));
        ok=order && appearance_.reorderTray(device,*order,error);
        if(ok)legacyTrayComponents_.insert(monitor);
    }
    if(ok){if(appearance_.nativeSessionActive())appearanceComponents_.insert(monitor);else appearanceComponents_.remove(monitor);}
    else status_=error;
    return ok;
}
bool TaskbarSettings::resetNativeComponents(const QString& monitor) {
    QString device,error;
    for(const auto& entry:layoutMonitors())if(entry.toMap()["id"].toString()==monitor)device=entry.toMap()["device"].toString();
    if(device.isEmpty()){status_=QStringLiteral("Монитор недоступен для подтверждения сброса.");return false;}
    const auto command="slots "+device.toLatin1()+" reset\n";
    const bool ok=legacyTrayComponents_.contains(monitor)?appearance_.reorderTray(device,0,error):
        appearanceComponents_.contains(monitor)?appearance_.placeComponents(command,device,error):componentSession_.placeComponents(command,device,error);
    if(!ok){status_=error;return false;}
    appearanceComponents_.remove(monitor);legacyTrayComponents_.remove(monitor);return true;
}
bool TaskbarSettings::applyComponentConfiguration(const QString& monitor,const QVariantMap& configuration) {
    if(appearanceTransaction_ || applying_)return false;
    if(!supportedComponentConfiguration(configuration)){status_=QStringLiteral("Недопустимая конфигурация компонентов.");emit changed();return false;}
    auto proposed=confirmedComponents_;proposed.insert(monitor,configuration);
    if(proposed.size()>16 || QJsonDocument(QJsonObject::fromVariantMap(proposed)).toJson(QJsonDocument::Compact).size()>65536)return false;
    const auto previous=activeComponents_.value(monitor).toMap();
    const auto previousConfirmed=confirmedComponents_;
    QSettings settings(QSettings::IniFormat,QSettings::UserScope,"NashellaShell","Taskbar");
    const QStringList keys{"confirmedComponentsV2","confirmedComponentV1","componentDraftsV1","resumeAppearance","resumeComponents"};
    QVariantMap previousSettings;
    for(const auto& key:keys)if(settings.contains(key))previousSettings.insert(key,settings.value(key));
    if(!applyNativeComponents(monitor,configuration)) {
        const auto error=status_;
        const bool preserved=appearance_.nativeSessionActive()?appearance_.previousPlacementPreserved():componentSession_.previousPlacementPreserved();
        if(!previous.isEmpty() && !preserved && !applyNativeComponents(monitor,previous)) {
            activeComponents_.remove(monitor);
            if(activeComponentMonitor_==monitor){activeComponentMonitor_.clear();activeComponentConfiguration_.clear();}
            status_=QStringLiteral("Перемещение и восстановление прежней позиции не подтверждены. Прежний порядок сохранён; повтор в этом сеансе отключён.");
        } else status_=error;
        emit changed();return false;
    }
    activeComponents_.insert(monitor,configuration);confirmedComponents_=proposed;
    activeComponentConfiguration_=configuration;activeComponentMonitor_=monitor;
    bool saved=persistConfirmedComponents() && saveComponentDraft(monitor,configuration);
    // Saving component-only placement must not resurrect an old disabled
    // islands/size profile at the next launch.
    settings.setValue("resumeComponents",true);
    settings.sync();saved=saved && settings.status()==QSettings::NoError;
    if(!saved) {
        bool rolledBack=previous.isEmpty()?resetNativeComponents(monitor):applyNativeComponents(monitor,previous);
        if(previous.isEmpty() || !rolledBack)activeComponents_.remove(monitor);else activeComponents_.insert(monitor,previous);
        confirmedComponents_=previousConfirmed;
        for(const auto& key:keys)if(previousSettings.contains(key))settings.setValue(key,previousSettings[key]);else settings.remove(key);
        settings.sync();
        activeComponentConfiguration_=activeComponents_.value(monitor).toMap();
        activeComponentMonitor_=activeComponentConfiguration_.isEmpty()?QString():monitor;
        status_=rolledBack?QStringLiteral("Не удалось применить макет; предыдущий макет восстановлен."):
            QStringLiteral("Макет применён, но состояние не удалось подтвердить.");
        emit changed();return false;
    }
    status_=::setResumeAtLogin(true)?QString():QStringLiteral("Макет сохранён, но автозапуск не удалось записать.");
    emit changed();return true;
}
bool TaskbarSettings::restoreComponentConfiguration(const QString& monitor) {
    bool found = false;
    for (const auto& entry : layoutMonitors()) if (entry.toMap().value("id").toString() == monitor) found = true;
    if (!found || pending_ || applying_ || appearanceTransaction_) return false;
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, "NashellaShell", "Taskbar");
    const bool confirmedTarget=confirmedComponents_.contains(monitor);
    if (activeComponents_.contains(monitor) && !resetNativeComponents(monitor)) {
        qWarning().noquote() << "Component restore:" << status_;
        status_ = QStringLiteral("Windows не подтвердила восстановление."); emit changed(); return false;
    }
    auto all = readDrafts(settings); all.remove(monitor);
    QString label;
    for (const auto& entry : layoutMonitors()) if (entry.toMap()["id"].toString() == monitor) label = entry.toMap()["label"].toString();
    int matchingScreens = 0;
    for (const auto screen : QGuiApplication::screens()) if (screen->name() == label) ++matchingScreens;
    if (matchingScreens == 1) for (const auto screen : QGuiApplication::screens()) if (screen->name() == label) all.remove(::monitorId(screen));
    activeComponents_.remove(monitor);confirmedComponents_.remove(monitor);
    if(activeComponentMonitor_==monitor){activeComponentMonitor_.clear();activeComponentConfiguration_.clear();}
    const bool persisted=persistConfirmedComponents();
    settings.setValue("componentDraftsV1",QJsonDocument(all).toJson(QJsonDocument::Compact));
    settings.sync();
    const bool resume=settings.value("resumeAppearance",false).toBool() || !confirmedComponents_.isEmpty();
    const bool saved=persisted && settings.status()==QSettings::NoError && (!confirmedTarget || ::setResumeAtLogin(resume));
    status_ = saved ? QString() : QStringLiteral("Черновик сохранён, но записать настройки не удалось.");
    emit changed(); return saved;
}


void TaskbarSettings::setResumeAtLogin(bool enabled) {
    if (resumeAtLogin_ == enabled) return;
    if (!::setResumeAtLogin(enabled)) {
        status_ = QStringLiteral("Не удалось изменить настройку автозапуска. Проверьте доступ к настройкам Windows.");
        emit changed();
        return;
    }
    resumeAtLogin_ = enabled;
    status_ = enabled
        ? QStringLiteral("Автозапуск восстановления включён.")
        : QStringLiteral("Автозапуск восстановления выключен.");
    emit changed();
}

