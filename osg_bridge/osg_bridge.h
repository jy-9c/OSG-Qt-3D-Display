/*
 * osg_bridge.h —— OSG 场景桥接 DLL 的纯 C 接口（多架飞机版本）
 *
 * 使用方：MinGW 编译的 Qt 程序（OSG_Qt_sub）。
 * 实现方：MSVC 编译的 osg_bridge.dll（内部链接 OSG 3.6.5 的 Release 库）。
 * 两侧只通过 C ABI 交互：指针、整数、double、结构体，规避两套 C++ ABI 不兼容的问题。
 */
#ifndef OSG_BRIDGE_H
#define OSG_BRIDGE_H

#ifdef __cplusplus
extern "C" {
#endif

/* 运行状态（osgb_get_info 的 state 字段） */
#define OSGB_STATE_IDLE    0   /* 就绪 / 未开始 / 已复位 */
#define OSGB_STATE_RUNNING 1   /* 运行中 */
#define OSGB_STATE_PAUSED  2   /* 已暂停 */

/* ---------- 飞机数量与航路点上限 ---------- */
#define OSGB_MAX_AIRCRAFT     16   /* 最多同时存在的飞机数量（允许删到 0 架；编号取未占用的最小编号，删除后可复用） */
#define OSGB_MAX_WAYPOINTS    32   /* 每架飞机最多航路点数 */

/* ---------- 飞机参数的默认值与有效范围 ----------
 * 这组宏是界面（输入框提示/恢复默认）与桥接 DLL（范围校验）共用的唯一口径。
 */
#define OSGB_DEFAULT_SPEED          0.45
#define OSGB_DEFAULT_ALTITUDE       0.16

#define OSGB_SPEED_MIN        0.05   /* 场景单位/秒 */
#define OSGB_SPEED_MAX        5.00
#define OSGB_ALTITUDE_MIN     0.02   /* 高于地表，场景单位 */
#define OSGB_ALTITUDE_MAX     2.00
#define OSGB_WAYPOINT_LAT_MIN (-85.0) /* 度，北纬为正 */
#define OSGB_WAYPOINT_LAT_MAX 85.0
#define OSGB_WAYPOINT_LON_MIN (-180.0) /* 度，东经为正 */
#define OSGB_WAYPOINT_LON_MAX 180.0

/* ---------- 调速（仿真时间倍率）范围 ---------- */
#define OSGB_TIME_SCALE_MIN   0.25
#define OSGB_TIME_SCALE_MAX   4.00

/* ---------- 视角预设（相机与观察目标的对应关系） ----------
 * 每个预设给出「相机位置 + 观察目标」；地月 / 地球近景 / 飞机跟随属于动态目标，
 * 每帧按当前仿真时间重新计算目标世界坐标，因此地球公转、自转或飞机移动时目标始终被正确跟踪。
 */
#define OSGB_CAMERA_FREE            (-1) /* 自由视角：用户在三维视图里拖动 / 滚轮 / 按键后进入 */
#define OSGB_CAMERA_OVERVIEW         0   /* 日地月整体：目标 = 太阳（世界原点），视野含地球公转轨道、地球与月球 */
#define OSGB_CAMERA_EARTH_MOON       1   /* 地月系统：目标 = 地球中心，视野含月球轨道与月球 */
#define OSGB_CAMERA_EARTH_CLOSE      2   /* 地球近景：目标 = 地球中心，相机位于地球向阳侧俯视 */
#define OSGB_CAMERA_FOLLOW_AIRCRAFT  3   /* 飞机跟随：目标 = 当前选中飞机，相机在其后上方 */
#define OSGB_CAMERA_CUSTOM           4   /* 自定义轨道相机：由 osgb_set_camera_orbit 设置，无对应预设按钮 */

/* ---------- 通用参数化轨道相机（osgb_set_camera_orbit） ---------- */
#define OSGB_CAMERA_TARGET_SUN        0   /* 太阳（世界原点） */
#define OSGB_CAMERA_TARGET_EARTH      1   /* 地球中心 */
#define OSGB_CAMERA_TARGET_MOON       2   /* 月球中心 */
#define OSGB_CAMERA_TARGET_AIRCRAFT   3   /* 当前选中飞机 */

/* ---------- 通用轨道相机的方位参考（reference） ----------
 * OSGB_CAMERA_REF_AUTO：保持原行为（太阳=世界 +Z；地球/月球=目标指向太阳；飞机=机尾方向）
 * 其他取值表示「视线锁定」：锁住 目标 → 参考天体 的连线方向，让参考天体在画面中的位置保持不变。
 * 此时 0° 方位角 = 相机位于目标背向参考天体的一侧，镜头沿「目标 → 参考天体」方向看去；
 * 180° = 相机位于目标与参考天体之间，镜头背对参考天体看向目标。
 * 参考天体随场景运动（地球公转、月球公转）时相机基准每帧随之旋转。 */
#define OSGB_CAMERA_REF_AUTO          0
#define OSGB_CAMERA_REF_SUN           1
#define OSGB_CAMERA_REF_EARTH         2
#define OSGB_CAMERA_REF_MOON          3

/* 参数有效范围（距离的实际上限还受目标半径限制：必须大于目标半径 + OSGB_CAMERA_MIN_CLEARANCE） */
#define OSGB_CAMERA_DISTANCE_MIN            0.75
#define OSGB_CAMERA_DISTANCE_MAX            200.0
#define OSGB_CAMERA_AZIMUTH_MIN             (-180.0) /* 度 */
#define OSGB_CAMERA_AZIMUTH_MAX             180.0
#define OSGB_CAMERA_ELEVATION_MIN           (-89.0)  /* 度；正值表示相机在目标上方 */
#define OSGB_CAMERA_ELEVATION_MAX           89.0
#define OSGB_CAMERA_MIN_CLEARANCE           0.60      /* 相机与目标表面至少保持的间隙（场景单位） */

/* 各目标在只给出 target 时的默认机位（界面 / 场景助手共用） */
#define OSGB_CAMERA_DEFAULT_DISTANCE_SUN      60.8
#define OSGB_CAMERA_DEFAULT_DISTANCE_EARTH    6.0
#define OSGB_CAMERA_DEFAULT_DISTANCE_MOON     1.4
#define OSGB_CAMERA_DEFAULT_DISTANCE_AIRCRAFT 1.55
#define OSGB_CAMERA_DEFAULT_AZIMUTH_DEG       15.0
#define OSGB_CAMERA_DEFAULT_ELEVATION_DEG     20.0

/* 航路点：球面上的经纬度（度） */
typedef struct OsgBridgeWaypoint
{
    double latitude;   /* 纬度，北纬为正，范围 [OSGB_WAYPOINT_LAT_MIN, OSGB_WAYPOINT_LAT_MAX] */
    double longitude;  /* 经度，东经为正，范围 [OSGB_WAYPOINT_LON_MIN, OSGB_WAYPOINT_LON_MAX] */
} OsgBridgeWaypoint;

/*
 * 一架飞机的可修改配置：
 *   航线 = 按顺序连接航路点形成的闭环（最后一点回到第一点循环飞行）。
 *   - waypointCount == 1：绕该航路点所在纬度圈向东持续循环（兼容原单机固定纬度航线）；
 *   - waypointCount >= 2：沿相邻航路点之间的大圆最短路径依次飞行，末点后回到首点循环。
 * 速度 / 高度 / 航迹显示均可独立设置，不同飞机互不影响；所有飞机共用仿真时钟，统一播放/暂停/复位。
 */
typedef struct OsgBridgeAircraftConfig
{
    double speed;          /* 飞行速度（场景单位/秒），范围 [OSGB_SPEED_MIN, OSGB_SPEED_MAX] */
    double altitude;       /* 巡航高度（高于地表，场景单位），范围 [OSGB_ALTITUDE_MIN, OSGB_ALTITUDE_MAX] */
    int    trailVisible;   /* 是否显示航迹（拖尾）：1 显示 / 0 隐藏 */
    int    waypointCount;  /* 航路点数量，范围 [1, OSGB_MAX_WAYPOINTS] */
    OsgBridgeWaypoint waypoints[OSGB_MAX_WAYPOINTS];
} OsgBridgeAircraftConfig;

/* 一架飞机的运行时状态（配置 + 当前位姿，全部来自场景真实状态） */
typedef struct OsgBridgeAircraftStatus
{
    int    id;             /* 飞机编号（当前场景内唯一；删除后释放编号，新飞机取最小未占用编号） */
    double speed;          /* 飞行速度（场景单位/秒） */
    double altitude;       /* 巡航高度（高于地表，场景单位） */
    int    trailVisible;   /* 航迹显示：1 显示 / 0 隐藏 */
    int    waypointCount;  /* 航路点数量 */
    OsgBridgeWaypoint waypoints[OSGB_MAX_WAYPOINTS];
    double latitude;       /* 当前位置纬度（度，北纬为正） */
    double longitude;      /* 当前位置经度（度，[-180, 180)） */
    double heading;        /* 航向（度，正北 = 0，顺时针增加，正东 = 90） */
    double period;         /* 绕航线一圈所需时间（秒） */
} OsgBridgeAircraftStatus;

/* ---------- 天体（太阳 / 地球 / 月球）参数与实时状态 ---------- */
#define OSGB_BODY_SUN    0   /* 太阳：位于世界原点 */
#define OSGB_BODY_EARTH  1   /* 地球 */
#define OSGB_BODY_MOON   2   /* 月球 */

/* 天体的演示参数与当前位姿（来自场景真实状态与同一份演示常量）：
 *   - 半径为球体半径（场景单位）；
 *   - 轨道半径为圆轨道半径（太阳=0，地球=18，月球=3.4）；
 *   - 周期单位为仿真秒（演示中做了时间压缩）；
 *   - 0 值表示该参数对当前天体不适用（如太阳无公转/自转周期、太阳与月球的倾角未设置）。 */
typedef struct OsgBridgeBodyInfo
{
    int    body;                /* OSGB_BODY_* */
    double radius;              /* 半径（场景单位） */
    double orbitRadius;         /* 公转轨道半径（场景单位）：太阳 0、地球 18、月球 3.4（绕地球） */
    double revolutionPeriod;    /* 公转周期（仿真秒）：太阳 0、地球 36、月球 8 */
    double rotationPeriod;      /* 自转周期（仿真秒）：太阳 0、地球 4、月球 8（潮汐锁定，与公转同步） */
    double axialTiltDeg;        /* 自转轴倾角（度）：地球 23.44，其余 0 表示未设置 */
    double orbitPhaseDeg;       /* 当前公转相位角（度，0~360，0° = 起始位置（世界 +X 轴））；太阳为 0 */
    double worldX;              /* 当前球心世界坐标 X（场景单位） */
    double worldY;              /* 当前球心世界坐标 Y（场景单位） */
    double worldZ;              /* 当前球心世界坐标 Z（场景单位） */
    double distanceToSun;       /* 球心到太阳中心（世界原点）的距离（场景单位） */
} OsgBridgeBodyInfo;

/* 场景全局信息（信息面板与状态栏用） */
typedef struct OsgBridgeInfo
{
    int    state;               /* OSGB_STATE_* */
    double simTime;             /* 仿真时间（秒） */
    double timeScale;           /* 仿真时间倍率（1.0 = 正常速度） */
    int    cameraPreset;        /* 当前视角：OSGB_CAMERA_*，FREE 表示自由视角，CUSTOM 表示通用参数化相机 */
    /* 以下字段仅当 cameraPreset == OSGB_CAMERA_CUSTOM 时有意义 */
    int    cameraTarget;        /* OSGB_CAMERA_TARGET_*：相机观察目标 */
    int    cameraTrack;         /* 1 = 每帧跟踪目标运动；0 = 固定机位 */
    double cameraDistance;      /* 相机到目标中心的距离（场景单位） */
    double cameraAzimuthDeg;    /* 方位角（度，-180~180） */
    double cameraElevationDeg;  /* 俯仰角（度，-89~89，正值表示在目标上方） */
    int    aircraftCount;       /* 当前场景中的飞机数量（可为 0） */
    int    selectedAircraftId;  /* 当前选中飞机编号；0 表示没有选中的飞机（含删空的情况） */
    double wingSpan;            /* 飞机翼展（场景单位） */
    int    trailSegments;       /* 航迹拖尾线段数 */
    int    aircraftModelLoaded; /* 飞机模型是否加载成功：1 成功；0 失败（此时添加飞机会失败） */
    char   resourceError[512];  /* UTF-8 资源加载失败说明；空字符串表示全部加载成功 */
} OsgBridgeInfo;

#ifdef OSGB_BUILDING_DLL
#define OSGB_API __declspec(dllexport)
#else
#define OSGB_API __declspec(dllimport)
#endif

/* 在 parentHwnd（Qt 控件的 winId）内创建子窗口并初始化 OSG 场景。
 * width/height 为窗口客户区像素尺寸（物理像素）；baseDir 为包含 assets/ 目录的根目录（UTF-8）。
 * 初始化成功后默认自带 1 架飞机（编号 1，赤道航线，对应原单机默认状态）。
 * 返回非空句柄表示成功；失败返回 NULL。 */
OSGB_API void* __cdecl osgb_create(void* parentHwnd, int width, int height, const char* baseDir);

/* 窗口尺寸变化：同步子窗口、相机视口、透视宽高比与 HUD 位置 */
OSGB_API void __cdecl osgb_resize(void* handle, int width, int height);

/* 渲染一帧（由 Qt 定时器驱动，约 60Hz）：运行状态下按「真实经过时间 × 时间倍率」推进仿真时钟 */
OSGB_API void __cdecl osgb_frame(void* handle);

/* 播放：从当前状态进入运行（未开始或已暂停均可）。返回 1 表示状态发生改变 */
OSGB_API int __cdecl osgb_play(void* handle);

/* 暂停：运行中 → 已暂停（所有飞机统一冻结）。返回 1 表示成功 */
OSGB_API int __cdecl osgb_pause(void* handle);

/* 继续：仅已暂停时可恢复运行。返回 1 表示成功 */
OSGB_API int __cdecl osgb_resume(void* handle);

/* 复位：仿真时间归零、所有飞机回到各自航线起点（第一航路点）、状态回到未开始、相机回到整体视角
 * （各飞机已设置的速度 / 高度 / 航路点 / 航迹开关与时间倍率保持不变） */
OSGB_API void __cdecl osgb_reset(void* handle);

/* 设置调速倍率（仿真时间流速）：超出范围会被夹到 [OSGB_TIME_SCALE_MIN, OSGB_TIME_SCALE_MAX]，
 * 非有限值忽略；运行/暂停状态下均可即时生效。 */
OSGB_API void __cdecl osgb_set_time_scale(void* handle, double scale);
OSGB_API double __cdecl osgb_get_time_scale(void* handle);

/* ---------- 多架飞机管理 ---------- */

/* 当前飞机数量 */
OSGB_API int __cdecl osgb_get_aircraft_count(void* handle);

/* 读取所有飞机编号（按编号升序写入 ids，最多 maxIds 个）；返回实际写入的数量 */
OSGB_API int __cdecl osgb_get_aircraft_ids(void* handle, int* ids, int maxIds);

/* 添加一架飞机（默认参数：默认速度/高度、航迹可见、单航路点在赤道并按编号错开起始经度），
 * 编号取当前未占用的最小编号（1..OSGB_MAX_AIRCRAFT，删除后释放可复用；删空后从 1 重新开始）。
 * 添加成功后自动选中新飞机。返回新飞机编号（> 0）；失败返回 0 并把中文原因写入 errorBuf。 */
OSGB_API int __cdecl osgb_add_aircraft(void* handle, char* errorBuf, int errorBufSize);

/* 删除指定飞机（允许删到 0 架；删除后该编号释放可复用）。
 * 若删除的是当前选中飞机：自动改选剩余飞机中编号最小的一架；若已无剩余飞机，selectedId 置 0，
 * HUD 状态文字清空，且若相机处于「飞机跟随」预设则自动回到「日地月整体」预设。
 * 返回 0 成功；非 0 失败并把中文原因写入 errorBuf。 */
OSGB_API int __cdecl osgb_remove_aircraft(void* handle, int id, char* errorBuf, int errorBufSize);

/* 选择当前操作对象（影响信息面板显示与「飞机跟随」视角目标）。返回 1 成功 / 0 编号不存在。 */
OSGB_API int __cdecl osgb_set_selected_aircraft(void* handle, int id);
OSGB_API int __cdecl osgb_get_selected_aircraft(void* handle);

/* 查询指定飞机的参数与当前位姿；成功返回 1，编号不存在返回 0 */
OSGB_API int __cdecl osgb_get_aircraft_status(void* handle, int id, OsgBridgeAircraftStatus* out);

/* 修改指定飞机的速度 / 高度 / 航路点 / 航迹开关：
 *   - 速度变化：保持飞机当前所在位置不跳变，继续按新速度飞行；
 *   - 高度变化：保持当前经纬度不跳变，航线示意线与航迹同步调整到新高度；
 *   - 航路点变化：飞机从新航线的第一个航路点重新出发；
 * 参数校验失败或飞机不存在时返回非 0，并把中文原因写入 errorBuf；成功返回 0。 */
OSGB_API int __cdecl osgb_update_aircraft(void* handle, int id, const OsgBridgeAircraftConfig* config,
                                          char* errorBuf, int errorBufSize);

/* 把指定飞机恢复为默认配置（默认速度/高度、按编号错开的赤道单航路点起始经度、航迹可见）。
 * 返回 0 成功；非 0 失败并写入 errorBuf。 */
OSGB_API int __cdecl osgb_reset_aircraft_default(void* handle, int id, char* errorBuf, int errorBufSize);

/* 切换指定飞机的航迹（拖尾）显示：返回 1 成功 / 0 编号不存在 */
OSGB_API int __cdecl osgb_set_trail_visible(void* handle, int id, int visible);

/* ---------- 视角预设 ---------- */

/* 切换视角预设（OSGB_CAMERA_OVERVIEW / EARTH_MOON / EARTH_CLOSE / FOLLOW_AIRCRAFT）：
 * 相机约 0.85 秒平滑过渡（smoothstep 缓入缓出）到新预设，之后持续跟踪该预设的观察目标。
 * 「飞机跟随」跟踪当前选中飞机（切换选中的飞机会平滑切换目标）。
 * 成功返回 1；参数越界、场景未就绪或没有可用飞机时请求跟随飞机返回 0。
 * 你在三维视图里按下鼠标、拖动、滚轮或按键后，预设自动解除并进入自由视角（OSGB_CAMERA_FREE）。 */
OSGB_API int  __cdecl osgb_set_camera_preset(void* handle, int preset);

/* 当前视角：OSGB_CAMERA_*（含 FREE / CUSTOM） */
OSGB_API int  __cdecl osgb_get_camera_preset(void* handle);

/* 设置通用参数化轨道相机（围绕目标自动计算相机位姿）：
 *   target: OSGB_CAMERA_TARGET_SUN / EARTH / MOON / AIRCRAFT（当前选中飞机）
 *   track:  1 = 每帧跟踪目标运动（地球公转、月球公转、飞机飞行时镜头跟随）；
 *           0 = 固定机位（相机停在设置时刻的世界位置，不随目标移动）
 *   distance: 相机到目标中心的距离（场景单位，[OSGB_CAMERA_DISTANCE_MIN, OSGB_CAMERA_DISTANCE_MAX]，
 *             且必须大于目标半径 + OSGB_CAMERA_MIN_CLEARANCE，避免镜头进入目标内部）
 *   azimuthDeg: 水平方位角（度，-180~180）。以目标基准方向为 0°，绕「上方向」正向旋转：
 *        太阳：基准方向 = 世界 +Z；地球 / 月球：基准方向 = 目标指向太阳的方向（向阳侧）；
 *        当前选中飞机：基准方向 = 机尾方向（-前进方向），上方向 = 飞机当地天顶
 *   elevationDeg: 俯仰角（度，-89~89）。正值表示相机在目标上方（沿上方向抬高）
 * 成功返回 1：视角状态变为 OSGB_CAMERA_CUSTOM，并以约 0.85 秒平滑过渡到新机位；
 * 失败返回 0，并把中文原因写入 errorBuf。用户操作三维视图后自动退出为 OSGB_CAMERA_FREE。 */
OSGB_API int  __cdecl osgb_set_camera_orbit(void* handle, int target, int track,
                                            double distance, double azimuthDeg, double elevationDeg,
                                            char* errorBuf, int errorBufSize);

/* 设置通用参数化轨道相机（带方位参考 / 视线锁定）：
 *   与 osgb_set_camera_orbit 相同，但多出 reference：
 *     OSGB_CAMERA_REF_AUTO（0）：与旧接口完全一致；
 *     OSGB_CAMERA_REF_SUN / EARTH / MOON：锁定「目标 → 参考天体」连线方向。
 *   reference 非 AUTO 时 azimuthDeg 的含义见上方常量说明（0°=背向参考天体一侧，镜头看向参考天体）。
 *   参考天体不能与观察目标相同；当前选中飞机以地球为参考时（方向与当地垂线重合）会返回 0。
 *   建议同时 track=1，否则相机在设置后冻结于当时位姿，不再随目标运动。 */
OSGB_API int  __cdecl osgb_set_camera_orbit_ref(void* handle, int target, int track, int reference,
                                                double distance, double azimuthDeg, double elevationDeg,
                                                char* errorBuf, int errorBufSize);

/* 当前自定义相机的方位参考：OSGB_CAMERA_REF_*（非自定义视角时返回 AUTO） */
OSGB_API int  __cdecl osgb_get_camera_reference(void* handle);

/* 查询场景全局信息 */
OSGB_API void __cdecl osgb_get_info(void* handle, OsgBridgeInfo* out);

/* 查询太阳 / 地球 / 月球（body = OSGB_BODY_*）的演示参数与当前世界坐标：
 * 成功返回 1；handle 或 body 无效、out 为空返回 0。 */
OSGB_API int __cdecl osgb_get_body_info(void* handle, int body, OsgBridgeBodyInfo* out);

/* 释放资源（关闭 GL 上下文与子窗口） */
OSGB_API void __cdecl osgb_destroy(void* handle);

#ifdef __cplusplus
}
#endif

#endif /* OSG_BRIDGE_H */
