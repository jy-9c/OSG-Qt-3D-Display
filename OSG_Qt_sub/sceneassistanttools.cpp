#include "sceneassistanttools.h"

#include "osgviewwidget.h"
#include "osg_bridge.h"

#include <QJsonDocument>
#include <QJsonValue>
#include <QStringList>
#include <cmath>

namespace
{
    QJsonObject makeError(const QString& message)
    {
        QJsonObject result;
        result.insert(QStringLiteral("ok"), false);
        result.insert(QStringLiteral("error"), message);
        return result;
    }

    QJsonObject makeOk(const QString& summary)
    {
        QJsonObject result;
        result.insert(QStringLiteral("ok"), true);
        result.insert(QStringLiteral("summary"), summary);
        return result;
    }

    QJsonObject errorWithSummary(const QString& summary)
    {
        QJsonObject result;
        result.insert(QStringLiteral("ok"), true);
        result.insert(QStringLiteral("summary"), summary);
        return result;
    }

    QString fmt2(double value)
    {
        return QString::number(value, 'f', 2);
    }

    double round3(double value)
    {
        return std::round(value * 1000.0) / 1000.0;
    }

    bool isFiniteNumber(double v)
    {
        return std::isfinite(v);
    }

    // 从 JSON 参数里读取数值：兼容数字与数字字符串
    bool readNumber(const QJsonObject& obj, const QString& key, double& out)
    {
        const QJsonValue value = obj.value(key);
        if (value.isDouble())
        {
            out = value.toDouble();
            return isFiniteNumber(out);
        }
        if (value.isString())
        {
            bool ok = false;
            out = value.toString().trimmed().toDouble(&ok);
            return ok && isFiniteNumber(out);
        }
        return false;
    }

    // 读取整数（编号）：兼容整数、整数值浮点数与数字字符串
    bool readInt(const QJsonObject& obj, const QString& key, int& out)
    {
        const QJsonValue value = obj.value(key);
        if (value.isDouble())
        {
            const double d = value.toDouble();
            if (!isFiniteNumber(d) || std::fabs(d - std::round(d)) > 1e-6)
            {
                return false;
            }
            out = static_cast<int>(std::llround(d));
            return true;
        }
        if (value.isString())
        {
            bool ok = false;
            const int parsed = value.toString().trimmed().toInt(&ok);
            if (ok)
            {
                out = parsed;
            }
            return ok;
        }
        return false;
    }

    bool readBoolLoose(const QJsonObject& obj, const QString& key, bool& out)
    {
        const QJsonValue value = obj.value(key);
        if (value.isBool())
        {
            out = value.toBool();
            return true;
        }
        if (value.isDouble())
        {
            out = value.toDouble() != 0.0;
            return true;
        }
        if (value.isString())
        {
            const QString text = value.toString().trimmed().toLower();
            if (text == QStringLiteral("true") || text == QStringLiteral("1") || text == QStringLiteral("显示") ||
                text == QStringLiteral("是"))
            {
                out = true;
                return true;
            }
            if (text == QStringLiteral("false") || text == QStringLiteral("0") || text == QStringLiteral("隐藏") ||
                text == QStringLiteral("否"))
            {
                out = false;
                return true;
            }
        }
        return false;
    }

    // 解析航路点数组（1~32 个，纬度 ±85°，经度 ±180°）
    bool parseWaypoints(const QJsonValue& value, int& count, OsgBridgeWaypoint out[OSGB_MAX_WAYPOINTS], QString& error)
    {
        if (!value.isArray())
        {
            error = QStringLiteral("waypoints 必须是数组，每项形如 {\"latitude\": 30, \"longitude\": 90}。");
            return false;
        }
        const QJsonArray array = value.toArray();
        if (array.isEmpty() || array.size() > OSGB_MAX_WAYPOINTS)
        {
            error = QStringLiteral("航路点数量必须在 1~%1 个之间，当前为 %2 个。").arg(OSGB_MAX_WAYPOINTS).arg(array.size());
            return false;
        }
        count = array.size();
        for (int i = 0; i < count; ++i)
        {
            if (!array.at(i).isObject())
            {
                error = QStringLiteral("第 %1 个航路点格式无效，应为 {\"latitude\": 纬度, \"longitude\": 经度}。").arg(i + 1);
                return false;
            }
            const QJsonObject wp = array.at(i).toObject();
            double lat = 0.0;
            double lon = 0.0;
            if (!readNumber(wp, QStringLiteral("latitude"), lat) || !readNumber(wp, QStringLiteral("longitude"), lon))
            {
                error = QStringLiteral("第 %1 个航路点的 latitude / longitude 无效，必须是数字。").arg(i + 1);
                return false;
            }
            if (lat < OSGB_WAYPOINT_LAT_MIN || lat > OSGB_WAYPOINT_LAT_MAX)
            {
                error = QStringLiteral("第 %1 个航路点纬度 %2 超出范围（%3 ~ %4 度）。")
                            .arg(i + 1)
                            .arg(fmt2(lat))
                            .arg(OSGB_WAYPOINT_LAT_MIN, 0, 'f', 0)
                            .arg(OSGB_WAYPOINT_LAT_MAX, 0, 'f', 0);
                return false;
            }
            if (lon < OSGB_WAYPOINT_LON_MIN || lon > OSGB_WAYPOINT_LON_MAX)
            {
                error = QStringLiteral("第 %1 个航路点经度 %2 超出范围（%3 ~ %4 度）。")
                            .arg(i + 1)
                            .arg(fmt2(lon))
                            .arg(OSGB_WAYPOINT_LON_MIN, 0, 'f', 0)
                            .arg(OSGB_WAYPOINT_LON_MAX, 0, 'f', 0);
                return false;
            }
            out[i].latitude = lat;
            out[i].longitude = lon;
        }
        return true;
    }

    bool parseWaypointValue(const QJsonValue& value, OsgBridgeAircraftConfig& config, QString& error)
    {
        int count = 0;
        OsgBridgeWaypoint points[OSGB_MAX_WAYPOINTS] = {};
        if (!parseWaypoints(value, count, points, error))
        {
            return false;
        }
        config.waypointCount = count;
        for (int i = 0; i < count; ++i)
        {
            config.waypoints[i] = points[i];
        }
        return true;
    }

    QJsonArray waypointsToJson(const OsgBridgeWaypoint* points, int count)
    {
        QJsonArray array;
        for (int i = 0; i < count; ++i)
        {
            QJsonObject wp;
            wp.insert(QStringLiteral("latitude"), round3(points[i].latitude));
            wp.insert(QStringLiteral("longitude"), round3(points[i].longitude));
            array.append(wp);
        }
        return array;
    }

    QJsonObject statusToJson(const OsgBridgeAircraftStatus& status)
    {
        QJsonObject obj;
        obj.insert(QStringLiteral("id"), status.id);
        obj.insert(QStringLiteral("speed"), round3(status.speed));
        obj.insert(QStringLiteral("altitude"), round3(status.altitude));
        obj.insert(QStringLiteral("trailVisible"), status.trailVisible != 0);
        obj.insert(QStringLiteral("waypointCount"), status.waypointCount);
        obj.insert(QStringLiteral("latitude"), round3(status.latitude));
        obj.insert(QStringLiteral("longitude"), round3(status.longitude));
        obj.insert(QStringLiteral("heading"), round3(status.heading));
        obj.insert(QStringLiteral("period"), round3(status.period));
        obj.insert(QStringLiteral("waypoints"), waypointsToJson(status.waypoints, status.waypointCount));
        return obj;
    }

    QString stateKey(int state)
    {
        switch (state)
        {
        case OSGB_STATE_RUNNING:
            return QStringLiteral("running");
        case OSGB_STATE_PAUSED:
            return QStringLiteral("paused");
        default:
            return QStringLiteral("idle");
        }
    }

    QString stateText(int state)
    {
        switch (state)
        {
        case OSGB_STATE_RUNNING:
            return QStringLiteral("运行中");
        case OSGB_STATE_PAUSED:
            return QStringLiteral("已暂停");
        default:
            return QStringLiteral("就绪（未开始）");
        }
    }

    QString cameraKey(int preset)
    {
        switch (preset)
        {
        case OSGB_CAMERA_OVERVIEW:
            return QStringLiteral("overview");
        case OSGB_CAMERA_EARTH_MOON:
            return QStringLiteral("earth_moon");
        case OSGB_CAMERA_EARTH_CLOSE:
            return QStringLiteral("earth_close");
        case OSGB_CAMERA_FOLLOW_AIRCRAFT:
            return QStringLiteral("follow_aircraft");
        case OSGB_CAMERA_CUSTOM:
            return QStringLiteral("custom");
        default:
            return QStringLiteral("free");
        }
    }

    QString cameraText(int preset)
    {
        switch (preset)
        {
        case OSGB_CAMERA_OVERVIEW:
            return QStringLiteral("日地月整体");
        case OSGB_CAMERA_EARTH_MOON:
            return QStringLiteral("地月系统");
        case OSGB_CAMERA_EARTH_CLOSE:
            return QStringLiteral("地球近景");
        case OSGB_CAMERA_FOLLOW_AIRCRAFT:
            return QStringLiteral("飞机跟随");
        case OSGB_CAMERA_CUSTOM:
            return QStringLiteral("自定义视角");
        default:
            return QStringLiteral("自由视角");
        }
    }

    QString orbitTargetKey(int target)
    {
        switch (target)
        {
        case OSGB_CAMERA_TARGET_SUN:
            return QStringLiteral("sun");
        case OSGB_CAMERA_TARGET_EARTH:
            return QStringLiteral("earth");
        case OSGB_CAMERA_TARGET_MOON:
            return QStringLiteral("moon");
        case OSGB_CAMERA_TARGET_AIRCRAFT:
            return QStringLiteral("aircraft");
        default:
            return QStringLiteral("unknown");
        }
    }

    QString orbitTargetText(int target)
    {
        switch (target)
        {
        case OSGB_CAMERA_TARGET_SUN:
            return QStringLiteral("太阳");
        case OSGB_CAMERA_TARGET_EARTH:
            return QStringLiteral("地球中心");
        case OSGB_CAMERA_TARGET_MOON:
            return QStringLiteral("月球中心");
        case OSGB_CAMERA_TARGET_AIRCRAFT:
            return QStringLiteral("当前选中飞机");
        default:
            return QStringLiteral("未知目标");
        }
    }

    QString orbitReferenceKey(int reference)
    {
        switch (reference)
        {
        case OSGB_CAMERA_REF_SUN:
            return QStringLiteral("sun");
        case OSGB_CAMERA_REF_EARTH:
            return QStringLiteral("earth");
        case OSGB_CAMERA_REF_MOON:
            return QStringLiteral("moon");
        default:
            return QStringLiteral("auto");
        }
    }

    QString orbitReferenceText(int reference)
    {
        switch (reference)
        {
        case OSGB_CAMERA_REF_SUN:
            return QStringLiteral("太阳");
        case OSGB_CAMERA_REF_EARTH:
            return QStringLiteral("地球");
        case OSGB_CAMERA_REF_MOON:
            return QStringLiteral("月球");
        default:
            return QStringLiteral("自动");
        }
    }

    // 视线锁定描述，例如「月球→地球」；未锁定时返回空字符串
    QString orbitLockText(int target, int reference)
    {
        if (reference == OSGB_CAMERA_REF_AUTO)
        {
            return QString();
        }
        QString targetBody;
        if (target == OSGB_CAMERA_TARGET_SUN)
        {
            targetBody = QStringLiteral("太阳");
        }
        else if (target == OSGB_CAMERA_TARGET_EARTH)
        {
            targetBody = QStringLiteral("地球");
        }
        else if (target == OSGB_CAMERA_TARGET_MOON)
        {
            targetBody = QStringLiteral("月球");
        }
        else
        {
            targetBody = QStringLiteral("当前选中飞机");
        }
        return QStringLiteral("%1→%2").arg(targetBody, orbitReferenceText(reference));
    }

    double defaultOrbitDistance(int target)
    {
        switch (target)
        {
        case OSGB_CAMERA_TARGET_EARTH:
            return OSGB_CAMERA_DEFAULT_DISTANCE_EARTH;
        case OSGB_CAMERA_TARGET_MOON:
            return OSGB_CAMERA_DEFAULT_DISTANCE_MOON;
        case OSGB_CAMERA_TARGET_AIRCRAFT:
            return OSGB_CAMERA_DEFAULT_DISTANCE_AIRCRAFT;
        case OSGB_CAMERA_TARGET_SUN:
        default:
            return OSGB_CAMERA_DEFAULT_DISTANCE_SUN;
        }
    }

    // 当前视角的文字描述（含自定义轨道相机参数与视线锁定参考）
    QString cameraDetailsText(const OsgBridgeInfo& info, bool hasSelected, int selectedId, int reference)
    {
        if (info.cameraPreset == OSGB_CAMERA_FOLLOW_AIRCRAFT && hasSelected)
        {
            return QStringLiteral("飞机跟随（目标 飞机 #%1）").arg(selectedId);
        }
        if (info.cameraPreset == OSGB_CAMERA_CUSTOM)
        {
            QString target = orbitTargetText(info.cameraTarget);
            if (info.cameraTarget == OSGB_CAMERA_TARGET_AIRCRAFT && hasSelected)
            {
                target += QStringLiteral(" #%1").arg(selectedId);
            }
            const QString lock = orbitLockText(info.cameraTarget, reference);
            const QString detail = (info.cameraTrack != 0 ? QStringLiteral("跟随") : QStringLiteral("固定机位")) +
                                   (lock.isEmpty() ? QString() : QStringLiteral("，视线锁定 %1").arg(lock));
            return QStringLiteral("自定义视角（目标 %1，%2，距离 %3，方位角 %4°，俯仰角 %5°）")
                .arg(target, detail)
                .arg(fmt2(info.cameraDistance))
                .arg(info.cameraAzimuthDeg, 0, 'f', 1)
                .arg(info.cameraElevationDeg, 0, 'f', 1);
        }
        return cameraText(info.cameraPreset);
    }

    QString routeDescription(int waypointCount)
    {
        return waypointCount <= 1 ? QStringLiteral("绕纬度圈循环") : QStringLiteral("大圆折线闭环");
    }

    QJsonObject toolFunction(const QString& name, const QString& description, const QJsonObject& properties,
                             const QStringList& required)
    {
        QJsonObject schema;
        schema.insert(QStringLiteral("type"), QStringLiteral("object"));
        schema.insert(QStringLiteral("properties"), properties);
        QJsonArray requiredArray;
        for (const QString& key : required)
        {
            requiredArray.append(key);
        }
        schema.insert(QStringLiteral("required"), requiredArray);

        QJsonObject function;
        function.insert(QStringLiteral("name"), name);
        function.insert(QStringLiteral("description"), description);
        function.insert(QStringLiteral("parameters"), schema);

        QJsonObject tool;
        tool.insert(QStringLiteral("type"), QStringLiteral("function"));
        tool.insert(QStringLiteral("function"), function);
        return tool;
    }

    QJsonObject property(const QString& type, const QString& description)
    {
        QJsonObject prop;
        prop.insert(QStringLiteral("type"), type);
        prop.insert(QStringLiteral("description"), description);
        return prop;
    }

    QJsonObject waypointsProperty()
    {
        QJsonObject lat = property(QStringLiteral("number"), QStringLiteral("纬度（度），北纬为正，范围 -85 ~ 85"));
        QJsonObject lon = property(QStringLiteral("number"), QStringLiteral("经度（度），东经为正，范围 -180 ~ 180"));
        QJsonObject props;
        props.insert(QStringLiteral("latitude"), lat);
        props.insert(QStringLiteral("longitude"), lon);
        QJsonObject item;
        item.insert(QStringLiteral("type"), QStringLiteral("object"));
        item.insert(QStringLiteral("properties"), props);
        item.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("latitude"), QStringLiteral("longitude")});

        QJsonObject prop;
        prop.insert(QStringLiteral("type"), QStringLiteral("array"));
        prop.insert(QStringLiteral("description"),
                    QStringLiteral("航路点列表，按飞行顺序闭环连接（1~32 个）：1 个=绕该纬度圈向东循环；"
                                   "2 个及以上=相邻点间大圆航线依次飞行。"));
        prop.insert(QStringLiteral("items"), item);
        return prop;
    }
}

QString sceneAssistantSystemPrompt()
{
    return QStringLiteral(
        "你是运行在 OSG 三维场景软件里的「场景助手」。场景为日地月系统与多架飞机编队，"
        "用户会用自然语言要求你查询状态或修改场景。\n"
        "工作规则：\n"
        "1. 场景操作与查询必须调用提供的工具完成，并且只依据工具返回的真实结果回答；失败时如实说明失败原因。\n"
        "2. 参数范围：速度 0.05~5.00 场景单位/秒；巡航高度 0.02~2.00；航路点纬度 -85~85°（北纬为正）、"
        "经度 -180~180°（东经为正）；航路点 1~32 个；时间倍率 0.25~4.00。用户未提到的参数保持默认或现状，不要擅自修改。\n"
        "3. 航线规则：1 个航路点=绕该纬度圈向东循环；2 个及以上=按顺序沿大圆连线闭环飞行；"
        "修改航路点后飞机会从新航线第一个航路点重新出发，修改速度/高度则不改变当前位置。\n"
        "4. 添加飞机不指定速度/高度时使用默认值（速度 0.45、高度 0.16、赤道单航路点）；新飞机编号由场景决定（取当前未占用的最小编号，删除后编号可复用，删空后从 #1 开始）。删除飞机允许删到 0 架（删空后仍可用 add_aircraft 再加回）。\n"
        "5. 用户说「当前飞机 / 选中的飞机」但未给出编号时，先调用 query_scene 获取 selectedAircraftId，再执行操作。\n"
        "6. 播放控制：未开始用 play，运行中用 pause，暂停后用 resume，复位用 reset（复位不会清除各飞机参数与调速倍率）。\n"
        "7. 回答用简体中文，简洁直接，说明实际执行结果和关键参数；不要输出 JSON、工具名或内部字段名。\n"
        "8. 视角：日地月整体 / 地月系统 / 地球近景 / 飞机跟随这 4 个固定视角用 set_camera_preset；"
        "其他视角需求（例如跟随月球、固定机位观察月球、从某个方向或高度看地球/太阳/飞机、改变观察距离等）用 set_camera。"
        "set_camera 的 target 只能是 sun/earth/moon/aircraft（当前选中飞机）；track=true 表示镜头跟随目标运动，"
        "false 为固定机位；distance/azimuth/elevation 省略时用该目标默认值。"
        "set_camera 可选 reference（auto/sun/earth/moon）：需要让地球或月球在画面中位置固定、或要求锁定某条连线方向时使用，"
        "例如「跟随月球并锁定月球→地球方向」用 target=moon、reference=earth、track=true，"
        "要同时看到地球与月球时再把 distance 设为 8~15；只说「跟随月球视角」不带锁定要求时用 target=moon、track=true，"
        "不要画蛇添足传 reference。不要用 set_camera_preset 代替 set_camera。");
}

QJsonArray sceneAssistantToolDefinitions()
{
    QJsonArray tools;

    tools.append(toolFunction(
        QStringLiteral("query_scene"),
        QStringLiteral("查询三维场景的真实状态：运行状态、仿真时间、时间倍率、当前视角（预设或自定义相机参数）、当前选中飞机、飞机总数，"
                       "以及每架飞机的速度、高度、当前位置、航向、航线周期、航迹开关与航路点。"),
        QJsonObject(), QStringList()));

    {
        QJsonObject props;
        props.insert(QStringLiteral("speed"), property(QStringLiteral("number"), QStringLiteral("飞行速度，0.05~5.00 场景单位/秒；不传用默认值")));
        props.insert(QStringLiteral("altitude"), property(QStringLiteral("number"), QStringLiteral("巡航高度，0.02~2.00；不传用默认值")));
        props.insert(QStringLiteral("waypoints"), waypointsProperty());
        tools.append(toolFunction(
            QStringLiteral("add_aircraft"),
            QStringLiteral("添加一架飞机并自动选中。可选指定速度、高度、航路点；省略则用默认值。返回新飞机编号（取当前未占用的最小编号，删除后的编号可复用；删空后从 #1 开始）。"),
            props, QStringList()));
    }

    {
        QJsonObject props;
        props.insert(QStringLiteral("id"), property(QStringLiteral("integer"), QStringLiteral("要删除的飞机编号")));
        tools.append(toolFunction(
            QStringLiteral("remove_aircraft"),
            QStringLiteral("删除指定编号的飞机（允许删到 0 架）。若删除当前选中飞机，会自动改选剩余飞机中编号最小的一架；删除后编号可复用；删空时自动退出「飞机跟随」视角。"),
            props, QStringList{QStringLiteral("id")}));
    }

    {
        QJsonObject props;
        props.insert(QStringLiteral("id"), property(QStringLiteral("integer"), QStringLiteral("要选中的飞机编号")));
        tools.append(toolFunction(
            QStringLiteral("select_aircraft"),
            QStringLiteral("选择当前操作对象（影响信息面板显示与「飞机跟随」视角的目标）。"),
            props, QStringList{QStringLiteral("id")}));
    }

    {
        QJsonObject props;
        props.insert(QStringLiteral("id"), property(QStringLiteral("integer"), QStringLiteral("要修改的飞机编号")));
        props.insert(QStringLiteral("speed"), property(QStringLiteral("number"), QStringLiteral("新的飞行速度，0.05~5.00 场景单位/秒")));
        props.insert(QStringLiteral("altitude"), property(QStringLiteral("number"), QStringLiteral("新的巡航高度，0.02~2.00")));
        props.insert(QStringLiteral("waypoints"), waypointsProperty());
        props.insert(QStringLiteral("trailVisible"), property(QStringLiteral("boolean"), QStringLiteral("是否显示该飞机的航迹（拖尾）")));
        tools.append(toolFunction(
            QStringLiteral("update_aircraft"),
            QStringLiteral("修改指定飞机的速度、高度、航路点或航迹显示；只改给出的字段，其余保持不变。"
                           "改速度/高度保持当前位置不跳变；改航路点后从新航线首点重新出发。"),
            props, QStringList{QStringLiteral("id")}));
    }

    {
        QJsonObject props;
        props.insert(QStringLiteral("id"), property(QStringLiteral("integer"), QStringLiteral("要恢复默认的飞机编号")));
        tools.append(toolFunction(
            QStringLiteral("reset_aircraft"),
            QStringLiteral("把指定飞机恢复为默认配置（默认速度 0.45、高度 0.16、赤道单航路点、显示航迹）。"),
            props, QStringList{QStringLiteral("id")}));
    }

    {
        QJsonObject preset;
        preset.insert(QStringLiteral("type"), QStringLiteral("string"));
        preset.insert(QStringLiteral("description"), QStringLiteral("视角预设名称"));
        preset.insert(QStringLiteral("enum"),
                      QJsonArray{QStringLiteral("overview"), QStringLiteral("earth_moon"),
                                 QStringLiteral("earth_close"), QStringLiteral("follow_aircraft")});
        QJsonObject props;
        props.insert(QStringLiteral("preset"), preset);
        tools.append(toolFunction(
            QStringLiteral("set_camera_preset"),
            QStringLiteral("切换 4 个固定视角预设（约 0.85 秒平滑过渡并持续跟踪目标）："
                           "overview=日地月整体（目标太阳）；earth_moon=地月系统（目标地球中心）；"
                           "earth_close=地球近景（目标地球中心）；follow_aircraft=飞机跟随当前选中飞机。"
                           "需要跟随月球、固定机位或自定义距离/角度时，改用 set_camera。"),
            props, QStringList{QStringLiteral("preset")}));
    }

    {
        QJsonObject target;
        target.insert(QStringLiteral("type"), QStringLiteral("string"));
        target.insert(QStringLiteral("description"), QStringLiteral("相机观察目标"));
        target.insert(QStringLiteral("enum"),
                      QJsonArray{QStringLiteral("sun"), QStringLiteral("earth"),
                                 QStringLiteral("moon"), QStringLiteral("aircraft")});
        QJsonObject props;
        props.insert(QStringLiteral("target"), target);
        props.insert(QStringLiteral("track"), property(
            QStringLiteral("boolean"),
            QStringLiteral("是否每帧跟随目标运动：true=跟随（默认，目标移动时镜头保持相对机位）；"
                           "false=固定机位（镜头停在设置时的世界位置，不随目标移动）")));
        QJsonObject reference;
        reference.insert(QStringLiteral("type"), QStringLiteral("string"));
        reference.insert(QStringLiteral("description"),
                         QStringLiteral("方位参考（默认 auto，也称视线锁定）：auto=沿用默认基准（太阳=世界 +Z；"
                                        "地球/月球=目标指向太阳方向；飞机=机尾方向）；sun/earth/moon=锁定"
                                        "「目标 → 参考天体」连线方向，使该天体在画面中的位置固定，月球公转 / 地球公转时"
                                        "镜头随之转动。锁定后方位角 0°=相机在目标背向参考天体的一侧，镜头沿"
                                        "「目标 → 参考天体」方向看；180°=相机位于目标与参考天体之间。"
                                        "参考天体不能与目标相同；参考地球对飞机目标无效（方向为竖直向下）。"
                                        "需要同时看到月球和地球时建议 target=moon、reference=earth、track=true，"
                                        "并把 distance 取 8~15，否则距离过近时月球会挡住地球。需配合 track=true 才会持续锁定"));
        reference.insert(QStringLiteral("enum"),
                         QJsonArray{QStringLiteral("auto"), QStringLiteral("sun"), QStringLiteral("earth"),
                                    QStringLiteral("moon")});
        props.insert(QStringLiteral("reference"), reference);
        props.insert(QStringLiteral("distance"), property(
            QStringLiteral("number"),
            QStringLiteral("相机到目标中心的距离（场景单位），范围 0.75~200；不传用目标默认值："
                           "太阳 60.8、地球 6.0、月球 1.4、当前选中飞机 1.55；"
                           "还需大于目标半径 + 0.6（太阳约 ≥3.6、地球 ≥1.7、月球 ≥0.92、飞机 ≥0.8）")));
        props.insert(QStringLiteral("azimuth"), property(
            QStringLiteral("number"),
            QStringLiteral("水平方位角（度，-180~180，默认 15）。reference=auto 时 0° 基准方向：太阳=世界 +Z 方向；"
                           "地球/月球=从目标指向太阳的方向（向阳侧）；当前选中飞机=机尾方向。"
                           "reference 为太阳/地球/月球时：0°=相机位于目标背向参考天体一侧（镜头沿目标→参考天体看），"
                           "180°=相机位于目标与参考天体之间。正值绕上方向旋转")));
        props.insert(QStringLiteral("elevation"), property(
            QStringLiteral("number"),
            QStringLiteral("俯仰角（度，-89~89，默认 20）。正值表示相机位于目标上方（沿上方向抬高）")));
        tools.append(toolFunction(
            QStringLiteral("set_camera"),
            QStringLiteral("通用参数化轨道相机（约 0.85 秒平滑过渡）：围绕指定目标（太阳/地球/月球/当前选中飞机）设置观察视角，"
                           "可指定是否跟随目标运动、方位参考（视线锁定）、距离、方位角和俯仰角。用于 4 个预设之外的视角，"
                           "例如「跟随月球视角」「固定机位看月球」「从上方近距离看地球」「把镜头绕当前飞机拉远到 2 倍距离」，"
                           "以及「跟随月球并锁定月球→地球连线方向，让地球在画面中的位置固定」"
                           "（target=moon、reference=earth、track=true、distance=10）。"
                           "只说目标时其余参数用目标默认值；「跟随月球视角」用 target=moon、track=true 即可。"),
            props, QStringList{QStringLiteral("target")}));
    }

    {
        QJsonObject action;
        action.insert(QStringLiteral("type"), QStringLiteral("string"));
        action.insert(QStringLiteral("description"), QStringLiteral("播放控制动作"));
        action.insert(QStringLiteral("enum"),
                      QJsonArray{QStringLiteral("play"), QStringLiteral("pause"),
                                 QStringLiteral("resume"), QStringLiteral("reset")});
        QJsonObject props;
        props.insert(QStringLiteral("action"), action);
        tools.append(toolFunction(
            QStringLiteral("control_playback"),
            QStringLiteral("控制仿真播放（所有飞机统一响应）：play=播放（未开始/暂停时可用），pause=暂停，"
                           "resume=继续（暂停后可用），reset=复位（仿真时间归零、所有飞机回到各自航线起点、视角回日地月整体）。"),
            props, QStringList{QStringLiteral("action")}));
    }

    {
        QJsonObject props;
        props.insert(QStringLiteral("scale"), property(QStringLiteral("number"), QStringLiteral("仿真时间倍率，0.25~4.00，1.00 为正常速度")));
        tools.append(toolFunction(
            QStringLiteral("set_time_scale"),
            QStringLiteral("设置仿真时间倍率（调速），范围 0.25~4.00，立即生效，播放/暂停时均可调整。"),
            props, QStringList{QStringLiteral("scale")}));
    }

    return tools;
}

QJsonObject executeSceneTool(const QString& name, const QJsonObject& args, OsgViewWidget* view)
{
    if (!view || !view->isReady())
    {
        return makeError(QStringLiteral("三维场景尚未就绪，无法执行操作。"));
    }

    if (name == QStringLiteral("query_scene"))
    {
        const OsgBridgeInfo info = view->info();
        const int selectedId = info.selectedAircraftId;
        OsgBridgeAircraftStatus selectedStatus{};
        const bool hasSelected = selectedId > 0 && view->aircraftStatus(selectedId, &selectedStatus);
        const int cameraReference = view->cameraReference();

        const QString aircraftSummary =
            info.aircraftCount > 0
                ? QStringLiteral("共 %1 架飞机，当前选中 飞机 #%2").arg(info.aircraftCount).arg(selectedId)
                : QStringLiteral("当前没有飞机（共 0 架，可随时用 add_aircraft 添加）");
        QJsonObject result = makeOk(
            QStringLiteral("场景状态：%1，仿真时间 %2 s，时间倍率 %3×，视角「%4」，%5。")
                .arg(stateText(info.state))
                .arg(fmt2(info.simTime))
                .arg(fmt2(info.timeScale))
                .arg(cameraDetailsText(info, hasSelected, selectedStatus.id, cameraReference))
                .arg(aircraftSummary));
        result.insert(QStringLiteral("state"), stateKey(info.state));
        result.insert(QStringLiteral("stateText"), stateText(info.state));
        result.insert(QStringLiteral("simTime"), round3(info.simTime));
        result.insert(QStringLiteral("timeScale"), round3(info.timeScale));
        result.insert(QStringLiteral("cameraPreset"), cameraKey(info.cameraPreset));
        result.insert(QStringLiteral("cameraText"), cameraText(info.cameraPreset));
        if (info.cameraPreset == OSGB_CAMERA_CUSTOM)
        {
            result.insert(QStringLiteral("cameraTarget"), orbitTargetKey(info.cameraTarget));
            result.insert(QStringLiteral("cameraReference"), orbitReferenceKey(cameraReference));
            result.insert(QStringLiteral("cameraTrack"), info.cameraTrack != 0);
            result.insert(QStringLiteral("cameraDistance"), round3(info.cameraDistance));
            result.insert(QStringLiteral("cameraAzimuth"), round3(info.cameraAzimuthDeg));
            result.insert(QStringLiteral("cameraElevation"), round3(info.cameraElevationDeg));
        }
        result.insert(QStringLiteral("aircraftCount"), info.aircraftCount);
        result.insert(QStringLiteral("selectedAircraftId"), selectedId);
        const QString resourceError = QString::fromUtf8(info.resourceError);
        if (!resourceError.isEmpty())
        {
            result.insert(QStringLiteral("resourceError"), resourceError);
        }

        QJsonArray aircraftArray;
        const QList<int> ids = view->aircraftIds();
        for (int id : ids)
        {
            OsgBridgeAircraftStatus status{};
            if (view->aircraftStatus(id, &status))
            {
                QJsonObject item = statusToJson(status);
                item.insert(QStringLiteral("selected"), id == selectedId);
                aircraftArray.append(item);
            }
        }
        result.insert(QStringLiteral("aircraft"), aircraftArray);
        return result;
    }

    if (name == QStringLiteral("add_aircraft"))
    {
        double speed = OSGB_DEFAULT_SPEED;
        double altitude = OSGB_DEFAULT_ALTITUDE;
        bool hasSpeed = false;
        bool hasAltitude = false;
        if (args.contains(QStringLiteral("speed")))
        {
            if (!readNumber(args, QStringLiteral("speed"), speed))
            {
                return makeError(QStringLiteral("速度参数无效，必须是数字。"));
            }
            if (speed < OSGB_SPEED_MIN || speed > OSGB_SPEED_MAX)
            {
                return makeError(QStringLiteral("速度 %1 超出有效范围 %2 ~ %3，未添加飞机。")
                                     .arg(fmt2(speed)).arg(fmt2(OSGB_SPEED_MIN)).arg(fmt2(OSGB_SPEED_MAX)));
            }
            hasSpeed = true;
        }
        if (args.contains(QStringLiteral("altitude")))
        {
            if (!readNumber(args, QStringLiteral("altitude"), altitude))
            {
                return makeError(QStringLiteral("高度参数无效，必须是数字。"));
            }
            if (altitude < OSGB_ALTITUDE_MIN || altitude > OSGB_ALTITUDE_MAX)
            {
                return makeError(QStringLiteral("高度 %1 超出有效范围 %2 ~ %3，未添加飞机。")
                                     .arg(fmt2(altitude)).arg(fmt2(OSGB_ALTITUDE_MIN)).arg(fmt2(OSGB_ALTITUDE_MAX)));
            }
            hasAltitude = true;
        }

        OsgBridgeAircraftConfig config{};
        config.speed = speed;
        config.altitude = altitude;
        config.trailVisible = 1;
        config.waypointCount = 1;
        config.waypoints[0] = OsgBridgeWaypoint{0.0, 0.0};
        bool hasWaypoints = false;
        if (args.contains(QStringLiteral("waypoints")))
        {
            QString wptError;
            if (!parseWaypointValue(args.value(QStringLiteral("waypoints")), config, wptError))
            {
                return makeError(wptError);
            }
            hasWaypoints = true;
        }

        QString error;
        const int newId = view->addAircraft(&error);
        if (newId <= 0)
        {
            return makeError(QStringLiteral("添加飞机失败：%1").arg(error.isEmpty() ? QStringLiteral("场景未返回新编号") : error));
        }

        // 以场景给新飞机的状态为底，再应用用户请求的初始参数（保证速度/高度/航路点真实写入场景）
        OsgBridgeAircraftStatus status{};
        if (!view->aircraftStatus(newId, &status))
        {
            view->removeAircraft(newId);
            return makeError(QStringLiteral("添加飞机后无法读取其状态，已撤销本次添加。"));
        }
        OsgBridgeAircraftConfig applied{};
        applied.speed = hasSpeed ? speed : status.speed;
        applied.altitude = hasAltitude ? altitude : status.altitude;
        applied.trailVisible = status.trailVisible;
        if (hasWaypoints)
        {
            applied.waypointCount = config.waypointCount;
            for (int i = 0; i < config.waypointCount; ++i)
            {
                applied.waypoints[i] = config.waypoints[i];
            }
        }
        else
        {
            applied.waypointCount = status.waypointCount;
            for (int i = 0; i < status.waypointCount; ++i)
            {
                applied.waypoints[i] = status.waypoints[i];
            }
        }

        if (!view->updateAircraft(newId, applied, &error))
        {
            view->removeAircraft(newId); // 参数写入失败时撤销，保持场景与用户预期一致
            return makeError(QStringLiteral("添加飞机时参数写入失败，已撤销添加：%1").arg(error));
        }

        OsgBridgeAircraftStatus finalStatus{};
        view->aircraftStatus(newId, &finalStatus);
        QJsonObject result = makeOk(
            QStringLiteral("已添加并选中 飞机 #%1：速度 %2，高度 %3，%4 个航路点（%5）%6。")
                .arg(newId)
                .arg(fmt2(finalStatus.speed))
                .arg(fmt2(finalStatus.altitude))
                .arg(finalStatus.waypointCount)
                .arg(routeDescription(finalStatus.waypointCount))
                .arg(finalStatus.trailVisible != 0 ? QStringLiteral("，航迹显示") : QStringLiteral("，航迹隐藏")));
        result.insert(QStringLiteral("id"), newId);
        result.insert(QStringLiteral("aircraft"), statusToJson(finalStatus));
        return result;
    }

    if (name == QStringLiteral("remove_aircraft"))
    {
        int id = 0;
        if (!readInt(args, QStringLiteral("id"), id) || id <= 0)
        {
            return makeError(QStringLiteral("删除飞机需要有效的整数编号 id。"));
        }
        QString error;
        if (!view->removeAircraft(id, &error))
        {
            return makeError(QStringLiteral("删除飞机失败：%1").arg(error));
        }
        const int selected = view->selectedAircraft();
        const int remaining = view->aircraftCount();
        const QString summary =
            remaining > 0
                ? QStringLiteral("已删除 飞机 #%1，当前选中 飞机 #%2，剩余 %3 架。").arg(id).arg(selected).arg(remaining)
                : QStringLiteral("已删除 飞机 #%1，场景中已无飞机（可随时用 add_aircraft 重新添加，编号可复用）。").arg(id);
        QJsonObject result = makeOk(summary);
        result.insert(QStringLiteral("removedId"), id);
        result.insert(QStringLiteral("selectedAircraftId"), selected);
        return result;
    }

    if (name == QStringLiteral("select_aircraft"))
    {
        int id = 0;
        if (!readInt(args, QStringLiteral("id"), id) || id <= 0)
        {
            return makeError(QStringLiteral("选择飞机需要有效的整数编号 id。"));
        }
        if (!view->setSelectedAircraft(id))
        {
            return makeError(QStringLiteral("选择失败：飞机 #%1 不存在，当前共有 %2 架飞机。").arg(id).arg(view->aircraftCount()));
        }
        QJsonObject result = makeOk(QStringLiteral("已选中 飞机 #%1（信息面板与飞机跟随视角目标同步切换）。").arg(id));
        result.insert(QStringLiteral("selectedAircraftId"), id);
        return result;
    }

    if (name == QStringLiteral("update_aircraft"))
    {
        int id = 0;
        if (!readInt(args, QStringLiteral("id"), id) || id <= 0)
        {
            return makeError(QStringLiteral("修改飞机需要有效的整数编号 id。"));
        }
        OsgBridgeAircraftStatus status{};
        if (!view->aircraftStatus(id, &status))
        {
            return makeError(QStringLiteral("飞机 #%1 不存在，当前共有 %2 架飞机。").arg(id).arg(view->aircraftCount()));
        }

        OsgBridgeAircraftConfig config{};
        config.speed = status.speed;
        config.altitude = status.altitude;
        config.trailVisible = status.trailVisible;
        config.waypointCount = status.waypointCount;
        for (int i = 0; i < status.waypointCount; ++i)
        {
            config.waypoints[i] = status.waypoints[i];
        }

        bool changed = false;
        QStringList changes;
        if (args.contains(QStringLiteral("speed")))
        {
            double speed = 0.0;
            if (!readNumber(args, QStringLiteral("speed"), speed))
            {
                return makeError(QStringLiteral("速度参数无效，必须是数字。"));
            }
            if (speed < OSGB_SPEED_MIN || speed > OSGB_SPEED_MAX)
            {
                return makeError(QStringLiteral("速度 %1 超出有效范围 %2 ~ %3，未修改。")
                                     .arg(fmt2(speed)).arg(fmt2(OSGB_SPEED_MIN)).arg(fmt2(OSGB_SPEED_MAX)));
            }
            config.speed = speed;
            changes.append(QStringLiteral("速度 %1").arg(fmt2(speed)));
            changed = true;
        }
        if (args.contains(QStringLiteral("altitude")))
        {
            double altitude = 0.0;
            if (!readNumber(args, QStringLiteral("altitude"), altitude))
            {
                return makeError(QStringLiteral("高度参数无效，必须是数字。"));
            }
            if (altitude < OSGB_ALTITUDE_MIN || altitude > OSGB_ALTITUDE_MAX)
            {
                return makeError(QStringLiteral("高度 %1 超出有效范围 %2 ~ %3，未修改。")
                                     .arg(fmt2(altitude)).arg(fmt2(OSGB_ALTITUDE_MIN)).arg(fmt2(OSGB_ALTITUDE_MAX)));
            }
            config.altitude = altitude;
            changes.append(QStringLiteral("高度 %1").arg(fmt2(altitude)));
            changed = true;
        }
        if (args.contains(QStringLiteral("waypoints")))
        {
            QString wptError;
            if (!parseWaypointValue(args.value(QStringLiteral("waypoints")), config, wptError))
            {
                return makeError(wptError);
            }
            changes.append(QStringLiteral("%1 个航路点（%2）").arg(config.waypointCount).arg(routeDescription(config.waypointCount)));
            changed = true;
        }
        if (args.contains(QStringLiteral("trailVisible")))
        {
            bool visible = true;
            if (!readBoolLoose(args, QStringLiteral("trailVisible"), visible))
            {
                return makeError(QStringLiteral("trailVisible 参数无效，应为 true 或 false。"));
            }
            config.trailVisible = visible ? 1 : 0;
            changes.append(visible ? QStringLiteral("航迹显示") : QStringLiteral("航迹隐藏"));
            changed = true;
        }
        if (!changed)
        {
            return makeError(QStringLiteral("没有可修改的字段：请提供 speed、altitude、waypoints 或 trailVisible 中至少一项。"));
        }

        QString error;
        if (!view->updateAircraft(id, config, &error))
        {
            return makeError(QStringLiteral("修改 飞机 #%1 失败：%2").arg(id).arg(error));
        }

        OsgBridgeAircraftStatus finalStatus{};
        view->aircraftStatus(id, &finalStatus);
        QString summary = QStringLiteral("飞机 #%1 已更新：%2；当前速度 %3，高度 %4，%5，航迹%6。")
                              .arg(id)
                              .arg(changes.join(QStringLiteral("，")))
                              .arg(fmt2(finalStatus.speed))
                              .arg(fmt2(finalStatus.altitude))
                              .arg(routeDescription(finalStatus.waypointCount))
                              .arg(finalStatus.trailVisible != 0 ? QStringLiteral("显示") : QStringLiteral("隐藏"));
        QJsonObject result = makeOk(summary);
        result.insert(QStringLiteral("id"), id);
        result.insert(QStringLiteral("aircraft"), statusToJson(finalStatus));
        return result;
    }

    if (name == QStringLiteral("reset_aircraft"))
    {
        int id = 0;
        if (!readInt(args, QStringLiteral("id"), id) || id <= 0)
        {
            return makeError(QStringLiteral("恢复默认需要有效的整数编号 id。"));
        }
        QString error;
        if (!view->resetAircraftDefault(id, &error))
        {
            return makeError(QStringLiteral("恢复默认失败：%1").arg(error));
        }
        OsgBridgeAircraftStatus status{};
        view->aircraftStatus(id, &status);
        QJsonObject result = makeOk(
            QStringLiteral("飞机 #%1 已恢复默认配置：速度 %2，高度 %3，赤道单航路点（绕纬度圈循环），航迹显示。")
                .arg(id).arg(fmt2(status.speed)).arg(fmt2(status.altitude)));
        result.insert(QStringLiteral("id"), id);
        result.insert(QStringLiteral("aircraft"), statusToJson(status));
        return result;
    }

    if (name == QStringLiteral("set_camera_preset"))
    {
        const QString raw = args.value(QStringLiteral("preset")).toString().trimmed().toLower();
        int preset = OSGB_CAMERA_FREE;
        if (raw == QStringLiteral("overview") || raw == QStringLiteral("整体") || raw == QStringLiteral("日地月整体"))
        {
            preset = OSGB_CAMERA_OVERVIEW;
        }
        else if (raw == QStringLiteral("earth_moon") || raw == QStringLiteral("地月系统") || raw == QStringLiteral("地月"))
        {
            preset = OSGB_CAMERA_EARTH_MOON;
        }
        else if (raw == QStringLiteral("earth_close") || raw == QStringLiteral("地球近景"))
        {
            preset = OSGB_CAMERA_EARTH_CLOSE;
        }
        else if (raw == QStringLiteral("follow_aircraft") || raw == QStringLiteral("飞机跟随") || raw == QStringLiteral("跟随"))
        {
            preset = OSGB_CAMERA_FOLLOW_AIRCRAFT;
        }
        else
        {
            return makeError(QStringLiteral("视角预设无效：「%1」。可选值：overview（日地月整体）、earth_moon（地月系统）、"
                                            "earth_close（地球近景）、follow_aircraft（飞机跟随）。"
                                            "如需跟随月球或其他自定义视角，请使用 set_camera。").arg(raw));
        }
        if (!view->setCameraPreset(preset))
        {
            if (preset == OSGB_CAMERA_FOLLOW_AIRCRAFT)
            {
                return makeError(QStringLiteral("切换「飞机跟随」失败：当前没有可用的飞机。"));
            }
            return makeError(QStringLiteral("切换视角预设失败。"));
        }
        const int selected = view->selectedAircraft();
        QString summary = QStringLiteral("视角已切换为「%1」，约 0.85 秒平滑过渡后持续跟踪目标")
                              .arg(cameraText(preset));
        if (preset == OSGB_CAMERA_FOLLOW_AIRCRAFT && selected > 0)
        {
            summary += QStringLiteral("（当前选中 飞机 #%1）").arg(selected);
        }
        summary += QStringLiteral("。");
        QJsonObject result = makeOk(summary);
        result.insert(QStringLiteral("cameraPreset"), cameraKey(preset));
        return result;
    }

    if (name == QStringLiteral("set_camera"))
    {
        const QString rawTarget = args.value(QStringLiteral("target")).toString().trimmed().toLower();
        int target = -1;
        if (rawTarget == QStringLiteral("sun") || rawTarget == QStringLiteral("太阳"))
        {
            target = OSGB_CAMERA_TARGET_SUN;
        }
        else if (rawTarget == QStringLiteral("earth") || rawTarget == QStringLiteral("地球"))
        {
            target = OSGB_CAMERA_TARGET_EARTH;
        }
        else if (rawTarget == QStringLiteral("moon") || rawTarget == QStringLiteral("月球") ||
                 rawTarget == QStringLiteral("月亮"))
        {
            target = OSGB_CAMERA_TARGET_MOON;
        }
        else if (rawTarget == QStringLiteral("aircraft") || rawTarget == QStringLiteral("selected_aircraft") ||
                 rawTarget == QStringLiteral("selected") || rawTarget == QStringLiteral("飞机") ||
                 rawTarget == QStringLiteral("当前飞机") || rawTarget == QStringLiteral("选中飞机") ||
                 rawTarget == QStringLiteral("当前选中飞机"))
        {
            target = OSGB_CAMERA_TARGET_AIRCRAFT;
        }
        else
        {
            return makeError(QStringLiteral("相机目标无效：「%1」。可选值：sun（太阳）、earth（地球）、moon（月球）、"
                                            "aircraft（当前选中飞机）。").arg(rawTarget));
        }

        bool track = true;
        if (args.contains(QStringLiteral("track")))
        {
            if (!readBoolLoose(args, QStringLiteral("track"), track))
            {
                return makeError(QStringLiteral("track 参数无效，应为 true（跟随目标）或 false（固定机位）。"));
            }
        }

        int reference = OSGB_CAMERA_REF_AUTO;
        if (args.contains(QStringLiteral("reference")) && !args.value(QStringLiteral("reference")).isNull())
        {
            const QString rawReference = args.value(QStringLiteral("reference")).toString().trimmed().toLower();
            if (rawReference.isEmpty() || rawReference == QStringLiteral("auto") ||
                rawReference == QStringLiteral("自动") || rawReference == QStringLiteral("default") ||
                rawReference == QStringLiteral("none"))
            {
                reference = OSGB_CAMERA_REF_AUTO;
            }
            else if (rawReference == QStringLiteral("sun") || rawReference == QStringLiteral("太阳"))
            {
                reference = OSGB_CAMERA_REF_SUN;
            }
            else if (rawReference == QStringLiteral("earth") || rawReference == QStringLiteral("地球"))
            {
                reference = OSGB_CAMERA_REF_EARTH;
            }
            else if (rawReference == QStringLiteral("moon") || rawReference == QStringLiteral("月球") ||
                     rawReference == QStringLiteral("月亮"))
            {
                reference = OSGB_CAMERA_REF_MOON;
            }
            else
            {
                return makeError(QStringLiteral("reference 参数无效：「%1」。可选值：auto（自动）、sun（太阳）、"
                                                "earth（地球）、moon（月球），未修改视角。").arg(rawReference));
            }
        }
        if (reference != OSGB_CAMERA_REF_AUTO)
        {
            const bool sameBody = (target == OSGB_CAMERA_TARGET_SUN && reference == OSGB_CAMERA_REF_SUN) ||
                                  (target == OSGB_CAMERA_TARGET_EARTH && reference == OSGB_CAMERA_REF_EARTH) ||
                                  (target == OSGB_CAMERA_TARGET_MOON && reference == OSGB_CAMERA_REF_MOON);
            if (sameBody)
            {
                return makeError(QStringLiteral("参考天体不能与观察目标相同，未修改视角。例如锁定月球→地球连线应使用 "
                                                "target=moon、reference=earth。"));
            }
            if (target == OSGB_CAMERA_TARGET_AIRCRAFT && reference == OSGB_CAMERA_REF_EARTH)
            {
                return makeError(QStringLiteral("参考地球对飞机目标无效（飞机到地球为竖直向下方向），"
                                                "请改用 reference=sun 或 moon，或用 auto，未修改视角。"));
            }
        }

        double distance = defaultOrbitDistance(target);
        if (args.contains(QStringLiteral("distance")))
        {
            if (!readNumber(args, QStringLiteral("distance"), distance))
            {
                return makeError(QStringLiteral("distance 参数无效，必须是数字。"));
            }
            if (distance < OSGB_CAMERA_DISTANCE_MIN || distance > OSGB_CAMERA_DISTANCE_MAX)
            {
                return makeError(QStringLiteral("相机距离 %1 超出有效范围 %2 ~ %3 场景单位，未修改视角。")
                                     .arg(fmt2(distance))
                                     .arg(fmt2(OSGB_CAMERA_DISTANCE_MIN))
                                     .arg(fmt2(OSGB_CAMERA_DISTANCE_MAX)));
            }
        }

        double azimuth = OSGB_CAMERA_DEFAULT_AZIMUTH_DEG;
        if (args.contains(QStringLiteral("azimuth")))
        {
            if (!readNumber(args, QStringLiteral("azimuth"), azimuth))
            {
                return makeError(QStringLiteral("azimuth 参数无效，必须是数字（度）。"));
            }
            if (azimuth < OSGB_CAMERA_AZIMUTH_MIN || azimuth > OSGB_CAMERA_AZIMUTH_MAX)
            {
                return makeError(QStringLiteral("方位角 %1° 超出有效范围 -180° ~ 180°，未修改视角。").arg(fmt2(azimuth)));
            }
        }

        double elevation = OSGB_CAMERA_DEFAULT_ELEVATION_DEG;
        if (args.contains(QStringLiteral("elevation")))
        {
            if (!readNumber(args, QStringLiteral("elevation"), elevation))
            {
                return makeError(QStringLiteral("elevation 参数无效，必须是数字（度）。"));
            }
            if (elevation < OSGB_CAMERA_ELEVATION_MIN || elevation > OSGB_CAMERA_ELEVATION_MAX)
            {
                return makeError(QStringLiteral("俯仰角 %1° 超出有效范围 -89° ~ 89°，未修改视角。").arg(fmt2(elevation)));
            }
        }

        QString error;
        if (!view->setCameraOrbit(target, track, distance, azimuth, elevation, reference, &error))
        {
            return makeError(QStringLiteral("设置相机失败：%1").arg(error));
        }

        const int selected = view->selectedAircraft();
        QString targetText = orbitTargetText(target);
        if (target == OSGB_CAMERA_TARGET_AIRCRAFT && selected > 0)
        {
            targetText += QStringLiteral("（当前选中 飞机 #%1）").arg(selected);
        }
        const QString lockText = orbitLockText(target, reference);
        const QString detail = (track ? QStringLiteral("跟随目标运动") : QStringLiteral("固定机位")) +
                               (lockText.isEmpty() ? QString() : QStringLiteral("，视线锁定 %1").arg(lockText));
        QJsonObject result = makeOk(
            QStringLiteral("视角已切换为自定义相机（约 0.85 秒平滑过渡）：目标 %1，%2，距离 %3，方位角 %4°，俯仰角 %5°。")
                .arg(targetText, detail)
                .arg(fmt2(distance))
                .arg(QString::number(azimuth, 'f', 1))
                .arg(QString::number(elevation, 'f', 1)));
        result.insert(QStringLiteral("cameraPreset"), QStringLiteral("custom"));
        result.insert(QStringLiteral("cameraTarget"), orbitTargetKey(target));
        result.insert(QStringLiteral("cameraReference"), orbitReferenceKey(reference));
        result.insert(QStringLiteral("cameraTrack"), track);
        result.insert(QStringLiteral("cameraDistance"), round3(distance));
        result.insert(QStringLiteral("cameraAzimuth"), round3(azimuth));
        result.insert(QStringLiteral("cameraElevation"), round3(elevation));
        return result;
    }

    if (name == QStringLiteral("control_playback"))
    {
        const QString action = args.value(QStringLiteral("action")).toString().trimmed().toLower();
        const int before = view->info().state;
        if (action == QStringLiteral("play"))
        {
            if (before == OSGB_STATE_RUNNING)
            {
                return errorWithSummary(QStringLiteral("仿真已在运行中，未重复触发播放。"));
            }
            if (before == OSGB_STATE_PAUSED)
            {
                view->resume();
            }
            else
            {
                view->play();
            }
        }
        else if (action == QStringLiteral("pause"))
        {
            if (before != OSGB_STATE_RUNNING)
            {
                return errorWithSummary(QStringLiteral("当前状态为「%1」，无需暂停。").arg(stateText(before)));
            }
            view->pause();
        }
        else if (action == QStringLiteral("resume"))
        {
            if (before == OSGB_STATE_RUNNING)
            {
                return errorWithSummary(QStringLiteral("仿真已在运行中，无需继续。"));
            }
            if (before != OSGB_STATE_PAUSED)
            {
                return errorWithSummary(QStringLiteral("当前状态为「%1」，尚未暂停，无法继续；如需开始请用播放（play）。")
                                            .arg(stateText(before)));
            }
            view->resume();
        }
        else if (action == QStringLiteral("reset"))
        {
            view->reset();
        }
        else
        {
            return makeError(QStringLiteral("播放控制动作无效：「%1」。可选：play、pause、resume、reset。").arg(action));
        }

        const OsgBridgeInfo after = view->info();
        QString summary;
        if (action == QStringLiteral("reset"))
        {
            summary = QStringLiteral("已复位：仿真时间归零，所有飞机回到各自航线起点，视角恢复「日地月整体」；"
                                     "各飞机速度/高度/航路点与时间倍率保持不变。");
        }
        else
        {
            summary = QStringLiteral("仿真状态：%1（当前仿真时间 %2 s）。").arg(stateText(after.state)).arg(fmt2(after.simTime));
        }
        QJsonObject result = makeOk(summary);
        result.insert(QStringLiteral("state"), stateKey(after.state));
        result.insert(QStringLiteral("stateText"), stateText(after.state));
        return result;
    }

    if (name == QStringLiteral("set_time_scale"))
    {
        double scale = 0.0;
        if (!readNumber(args, QStringLiteral("scale"), scale))
        {
            return makeError(QStringLiteral("时间倍率参数无效，必须是数字。"));
        }
        if (scale < OSGB_TIME_SCALE_MIN || scale > OSGB_TIME_SCALE_MAX)
        {
            return makeError(QStringLiteral("时间倍率 %1 超出有效范围 %2 ~ %3，未修改。")
                                 .arg(fmt2(scale)).arg(fmt2(OSGB_TIME_SCALE_MIN)).arg(fmt2(OSGB_TIME_SCALE_MAX)));
        }
        view->setTimeScale(scale);
        const double actual = view->timeScale();
        QJsonObject result = makeOk(QStringLiteral("时间倍率已设为 %1×（%2）。")
                                        .arg(fmt2(actual))
                                        .arg(std::fabs(actual - 1.0) < 1e-6 ? QStringLiteral("正常速度")
                                                                            : (actual < 1.0 ? QStringLiteral("慢放") : QStringLiteral("快放"))));
        result.insert(QStringLiteral("timeScale"), round3(actual));
        return result;
    }

    return makeError(QStringLiteral("未知工具：%1（不支持的场景操作）。").arg(name));
}

QString describeSceneToolCall(const QString& name, const QJsonObject& args)
{
    const QString compact = QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact));
    QString display = compact.size() > 140 ? compact.left(137) + QStringLiteral("...") : compact;
    return QStringLiteral("%1(%2)").arg(name, display);
}
