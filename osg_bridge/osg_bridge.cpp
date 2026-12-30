// osg_bridge.cpp —— 太阳系-飞机 OSG 场景 + Qt 嵌入桥接 DLL（MSVC 编译）
//
// 为什么单独做成 DLL：本机 OSG 3.6.5 是 MSVC 构建的，而 OSG_Qt 工程用的是 Qt MinGW 套件，
// 两套 C++ ABI 不能直接链接。这里把 OSG 场景封装成纯 C 接口（extern "C"，只用指针/整数/结构体），
// Qt(MinGW) 侧通过 import lib 调用本 DLL；DLL 在自己的子窗口里创建 OpenGL 上下文并渲染。
//
// 场景图结构（与 ConsoleApplication1.cpp 相同，所有对象挂在同一个 root 下）：
//
//   root
//   ├── skyDome（星空背景，不参与光照）
//   ├── sun（太阳，位于原点，自发光的纹理球）
//   ├── sunLight（位于太阳位置的点光源，照亮地球、月球和地表物体）
//   ├── earthOrbit（地球公转节点：绕 Y 轴旋转）
//   │   └── earthSystem（平移节点：位于公转半径上，地球+月球整体随它移动）
//   │       ├── earthTilt（地轴倾斜 23.44°）
//   │       │   └── earthSpin（地球自转节点：绕自身 Y 轴旋转）
//   │       │       └── earthAxisAlignment（固定旋转：贴图球体极轴 +Z 对齐到地轴 +Y）
//   │       │           ├── earth（地球球体，贴图随自转一起转）
//   │       │           ├── beijingAircraft（北京地表静态飞机，随地球自转/公转）
//   │       │           ├── dynamicAircraft（动态飞机，沿固定纬度航线循环飞行）
//   │       │           ├── flightRouteRing（固定纬度航线示意圆环）
//   │       │           └── flightTrail（动态飞机身后的拖尾轨迹线）
//   │       ├── moonOrbit（月球公转节点：绕 Y 轴旋转）
//   │       │   └── moonPivot（平移到月球轨道半径）→ moon（月球球体）
//   │       └── moonOrbitRing（月球轨道示意圆环）
//   ├── earthOrbitRing（地球公转轨道示意圆环）
//   └── statusHud（屏幕左上角状态文字：速度 / 高度 / 周期 / 经纬度 / 航向）

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <osgViewer/Viewer>
#include <osgViewer/ViewerEventHandlers>
#include <osgGA/TrackballManipulator>
#include <osgGA/GUIEventAdapter>
#include <osgDB/ReadFile>
#include <osg/Group>
#include <osg/Geode>
#include <osg/Geometry>
#include <osg/ShapeDrawable>
#include <osg/Texture2D>
#include <osg/Material>
#include <osg/Light>
#include <osg/LightSource>
#include <osg/MatrixTransform>
#include <osg/PositionAttitudeTransform>
#include <osg/LineWidth>
#include <osg/BlendFunc>
#include <osg/FrameStamp>
#include <osg/NodeCallback>
#include <osg/Program>
#include <osg/Shader>
#include <osg/Uniform>
#include <osg/Math>
#include <osg/ComputeBoundsVisitor>
#include <osg/Camera>
#include <osgText/Text>
#include <osgViewer/api/Win32/GraphicsWindowWin32>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <map>
#include <sstream>
#include <string>

#include "osg_bridge.h"

namespace
{
    // ---------- 资源根目录（由 osgb_create 传入，DLL 内部拼接 "assets/xxx"） ----------
    std::string g_baseDir;
    std::string assetFile(const std::string& relative)
    {
        return g_baseDir + "/" + relative;
    }

    // ---------- 资源加载失败记录：集中汇总后在信息面板/参数面板给出提示 ----------
    std::string g_resourceErrors;
    // 飞机模型（assets/cessna.osg）是否加载成功：界面据此区分「模型加载失败」与「当前没有飞机（已删空）」
    bool g_aircraftModelAvailable = true;
    // 场景中没有任何飞机时 HUD 左上角显示的文字（OSG 内置字体仅支持 ASCII）
    const char* const NO_AIRCRAFT_HUD_TEXT = "No aircraft (use Add Aircraft in the left panel)";
    void recordResourceError(const std::string& message)
    {
        if (g_resourceErrors.find(message) != std::string::npos)
        {
            return;
        }
        if (!g_resourceErrors.empty())
        {
            g_resourceErrors += "；";
        }
        g_resourceErrors += message;
    }

    // ---------- 仿真时钟：由外部（Qt 按钮）控制，暂停时停止累加，复位时归零 ----------
    struct SimClock
    {
        double simTime = 0.0;
    };

    // ---------- 尺寸（仅用于视觉展示，不是真实天文比例） ----------
    const float  SUN_RADIUS             = 3.0f;
    const float  EARTH_RADIUS           = 1.1f;
    const float  MOON_RADIUS            = 0.32f;
    const float  EARTH_ORBIT_RADIUS     = 18.0f;
    const float  MOON_ORBIT_RADIUS      = 3.4f;
    const float  SKY_RADIUS             = 300.0f;
    const double EARTH_AXIAL_TILT_DEG   = 23.44;

    // ---------- 北京位置与地表飞机（飞机尺寸为便于观察而放大，不是真实比例） ----------
    const double BEIJING_LATITUDE_DEG  = 39.9042;   // 北纬
    const double BEIJING_LONGITUDE_DEG = 116.4074;  // 东经
    const float  AIRCRAFT_WING_SPAN    = 0.28f;     // 目标翼展（地球半径 1.1）

    // ---------- 飞机显示常量（参数默认值与有效范围在 osg_bridge.h，界面与本文件共用） ----------
    const float  FLIGHT_AIRCRAFT_SPAN = 0.26f;  // 动态飞机的翼展（场景单位），仅影响视觉大小
    const int    TRAIL_SEGMENTS       = 60;     // 航迹拖尾的线段数
    const float  ROUTE_RING_ALPHA     = 0.35f;  // 航线示意线的不透明度（0 全透明，1 不透明）

    // ---------- 窗口与界面 ----------
    const int    WINDOW_WIDTH  = 1280;
    const int    WINDOW_HEIGHT = 800;

    // ---------- 演示周期（秒）：为便于观察做了时间压缩 ----------
    const double EARTH_REVOLUTION_SECONDS = 36.0;   // 地球绕太阳公转一周
    const double EARTH_ROTATION_SECONDS   = 4.0;    // 地球自转一周
    const double MOON_REVOLUTION_SECONDS  = 8.0;    // 月球绕地球公转一周

    // ---------- 贴图加载 ----------
    osg::ref_ptr<osg::Texture2D> loadTexture(const std::string& fileName)
    {
        const std::string path = assetFile(fileName);
        osg::ref_ptr<osg::Image> image = osgDB::readImageFile(path);
        if (!image)
        {
            OSG_WARN << "Failed to load texture: " << path << std::endl;
            recordResourceError("贴图加载失败：" + fileName);
            return 0;
        }

        osg::ref_ptr<osg::Texture2D> texture = new osg::Texture2D;
        texture->setImage(image.get());
        texture->setWrap(osg::Texture::WRAP_S, osg::Texture::REPEAT);
        texture->setWrap(osg::Texture::WRAP_T, osg::Texture::CLAMP_TO_EDGE);
        texture->setFilter(osg::Texture::MIN_FILTER, osg::Texture::LINEAR_MIPMAP_LINEAR);
        texture->setFilter(osg::Texture::MAG_FILTER, osg::Texture::LINEAR);
        return texture;
    }

    // ---------- 太阳光照着色器（逐像素计算 N·L，形成明暗半球与柔和晨昏线） ----------
    // 光照在球体自身局部坐标系里计算：sunLocalPosition 由动画回调每帧根据太阳世界坐标
    // （原点）和该天体的世界矩阵求逆得到，所以无论公转、自转怎么组合，亮面始终朝向太阳。
    static const char* SUNLIT_VERTEX_SHADER =
        "varying vec3 vLocalPosition;\n"
        "varying vec3 vLocalNormal;\n"
        "varying vec2 vTexCoord;\n"
        "void main()\n"
        "{\n"
        "    vLocalPosition = gl_Vertex.xyz;\n"
        "    vLocalNormal = gl_Normal;\n"
        "    vTexCoord = gl_MultiTexCoord0.st;\n"
        "    gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex;\n"
        "}\n";

    static const char* SUNLIT_FRAGMENT_SHADER =
        "uniform sampler2D baseMap;\n"
        "uniform vec3 sunLocalPosition;\n"
        "uniform float nightLevel;\n"
        "varying vec3 vLocalPosition;\n"
        "varying vec3 vLocalNormal;\n"
        "varying vec2 vTexCoord;\n"
        "void main()\n"
        "{\n"
        "    vec3 N = normalize(vLocalNormal);\n"
        "    vec3 L = normalize(sunLocalPosition - vLocalPosition);\n"
        "    float ndl = dot(N, L);\n"
        "    float lit = smoothstep(-0.12, 0.18, ndl);\n"
        "    float diffuse = max(ndl, 0.0);\n"
        "    float intensity = nightLevel + (1.0 - nightLevel) * lit * (0.22 + 0.78 * diffuse);\n"
        "    vec3 base = texture2D(baseMap, vTexCoord).rgb;\n"
        "    gl_FragColor = vec4(base * intensity * vec3(1.0, 0.985, 0.95), 1.0);\n"
        "}\n";

    // ---------- 带贴图的球体（太阳、星空等不参与逐像素光照的对象使用） ----------
    osg::ref_ptr<osg::Geode> createTexturedSphere(float radius, const std::string& textureFile)
    {
        osg::ref_ptr<osg::TessellationHints> hints = new osg::TessellationHints;
        hints->setDetailRatio(2.0f);

        osg::ref_ptr<osg::ShapeDrawable> sphere =
            new osg::ShapeDrawable(new osg::Sphere(osg::Vec3(0.0f, 0.0f, 0.0f), radius), hints.get());
        sphere->setColor(osg::Vec4(1.0f, 1.0f, 1.0f, 1.0f));

        osg::ref_ptr<osg::Geode> geode = new osg::Geode;
        geode->addDrawable(sphere.get());

        if (osg::ref_ptr<osg::Texture2D> texture = loadTexture(textureFile))
        {
            geode->getOrCreateStateSet()->setTextureAttributeAndModes(0, texture.get(), osg::StateAttribute::ON);
        }
        return geode;
    }

    // ---------- 太阳 ----------
    osg::ref_ptr<osg::Node> createSun()
    {
        osg::ref_ptr<osg::Geode> sun = createTexturedSphere(SUN_RADIUS, "assets/sun.jpg");
        osg::StateSet* stateset = sun->getOrCreateStateSet();
        // 太阳自发光：关闭光照，直接显示贴图颜色
        stateset->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
        return sun;
    }

    // ---------- 太阳点光源 ----------
    osg::ref_ptr<osg::LightSource> createSunLight()
    {
        osg::ref_ptr<osg::Light> light = new osg::Light;
        light->setLightNum(0);
        light->setPosition(osg::Vec4(0.0f, 0.0f, 0.0f, 1.0f)); // 世界坐标原点（太阳中心）
        light->setAmbient(osg::Vec4(0.10f, 0.10f, 0.12f, 1.0f));
        light->setDiffuse(osg::Vec4(1.0f, 0.97f, 0.90f, 1.0f));
        light->setSpecular(osg::Vec4(0.8f, 0.8f, 0.8f, 1.0f));
        light->setConstantAttenuation(1.0f);
        light->setLinearAttenuation(0.0f);
        light->setQuadraticAttenuation(0.0f);

        osg::ref_ptr<osg::LightSource> lightSource = new osg::LightSource;
        lightSource->setLight(light.get());
        lightSource->setReferenceFrame(osg::LightSource::ABSOLUTE_RF);
        return lightSource;
    }

    // ---------- 星空背景球（从内部观看） ----------
    osg::ref_ptr<osg::Geode> createSkyDome()
    {
        osg::ref_ptr<osg::Geode> sky = createTexturedSphere(SKY_RADIUS, "assets/stars_space.png");
        osg::StateSet* stateset = sky->getOrCreateStateSet();
        stateset->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
        stateset->setMode(GL_CULL_FACE, osg::StateAttribute::OFF);
        stateset->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF);
        stateset->setRenderBinDetails(-1, "RenderBin"); // 先画背景，再画天体
        return sky;
    }

    // ---------- 受太阳方向照亮的球体（地球 / 月球） ----------
    // 输出 sunLocalPosition 供动画回调每帧更新
    osg::ref_ptr<osg::Geode> createSunLitBody(float radius,
                                              const std::string& textureFile,
                                              float nightLevel,
                                              osg::ref_ptr<osg::Uniform>& outSunLocalPosition)
    {
        osg::ref_ptr<osg::TessellationHints> hints = new osg::TessellationHints;
        hints->setDetailRatio(3.0f);

        osg::ref_ptr<osg::ShapeDrawable> sphere =
            new osg::ShapeDrawable(new osg::Sphere(osg::Vec3(0.0f, 0.0f, 0.0f), radius), hints.get());
        sphere->setColor(osg::Vec4(1.0f, 1.0f, 1.0f, 1.0f));

        osg::ref_ptr<osg::Geode> geode = new osg::Geode;
        geode->addDrawable(sphere.get());

        osg::ref_ptr<osg::Program> program = new osg::Program;
        program->setName("SunLitBodyProgram");
        program->addShader(new osg::Shader(osg::Shader::VERTEX, SUNLIT_VERTEX_SHADER));
        program->addShader(new osg::Shader(osg::Shader::FRAGMENT, SUNLIT_FRAGMENT_SHADER));

        outSunLocalPosition = new osg::Uniform("sunLocalPosition", osg::Vec3(0.0f, 0.0f, 0.0f));

        osg::StateSet* stateset = geode->getOrCreateStateSet();
        if (osg::ref_ptr<osg::Texture2D> texture = loadTexture(textureFile))
        {
            stateset->setTextureAttributeAndModes(0, texture.get(), osg::StateAttribute::ON);
        }
        stateset->addUniform(new osg::Uniform("baseMap", 0));
        stateset->addUniform(new osg::Uniform("nightLevel", nightLevel));
        stateset->addUniform(outSunLocalPosition.get());
        stateset->setAttributeAndModes(program.get(), osg::StateAttribute::ON);
        stateset->setMode(GL_LIGHTING, osg::StateAttribute::OFF); // 光照已在着色器内逐像素完成
        return geode;
    }

    // ---------- 球体本地极轴对齐 ----------
    // ShapeDrawable::Sphere 的纹理参数化里 +Z 是北极（v=1 → 图片顶部），
    // 用一个固定的绕 X 轴 −90° 旋转把本地 +Z 转成场景地轴 +Y。
    osg::Matrix earthAxisAlignmentMatrix()
    {
        return osg::Matrix::rotate(-osg::PI * 0.5, osg::X_AXIS);
    }

    // ---------- 经纬度 → 球体本地单位法线 ----------
    // 贴图是等距柱状投影（u 从西经 180° 到东经 180°，v 从南极到北极）；
    // 球体本地参数化为 angle = 2π·u，点 = (cosφ·cos angle, cosφ·sin angle, sinφ)。
    osg::Vec3 unitNormalFromLatLon(float latitudeDeg, float longitudeDeg)
    {
        const float lat = osg::DegreesToRadians(latitudeDeg);
        const float angle = osg::PI + osg::DegreesToRadians(longitudeDeg); // 2π·(0.5 + lon/360)
        const float cosLat = std::cos(lat);
        return osg::Vec3(cosLat * std::cos(angle), cosLat * std::sin(angle), std::sin(lat));
    }

    // ---------- 地球 ----------
    osg::ref_ptr<osg::Geode> createEarth(osg::ref_ptr<osg::Uniform>& outSunLocalPosition)
    {
        // 夜面保留 4% 的环境亮度，避免背光面纯黑成一团；其余靠太阳方向逐像素衰减
        return createSunLitBody(EARTH_RADIUS, "assets/earth.jpg", 0.04f, outSunLocalPosition);
    }

    // ---------- 月球 ----------
    osg::ref_ptr<osg::Geode> createMoon(osg::ref_ptr<osg::Uniform>& outSunLocalPosition)
    {
        return createSunLitBody(MOON_RADIUS, "assets/moon_nasa_2k.jpg", 0.035f, outSunLocalPosition);
    }

    // ---------- 飞机模型加载（静态飞机与动态飞机共用） ----------
    struct AircraftModel
    {
        osg::ref_ptr<osg::Node> node;
        float scale;       // 模型原始尺寸 → 目标翼展的缩放系数
        float baseOffset;  // 模型原点到最低点（起落架）的距离（已缩放）
    };

    bool loadAircraftModel(const std::string& fileName, float targetSpan, AircraftModel& out)
    {
        out.node = osgDB::readNodeFile(assetFile(fileName));
        if (!out.node)
        {
            OSG_WARN << "Failed to load aircraft model: " << assetFile(fileName) << std::endl;
            recordResourceError("模型加载失败：" + fileName);
            g_aircraftModelAvailable = false;
            return false;
        }
        g_aircraftModelAvailable = true;

        // cessna.osg 的原始朝向：+Z 向上、机头朝 −Y、两翼沿 ±X 展开（包围盒 44.3 × 36.3 × 10.2）
        osg::ComputeBoundsVisitor boundsVisitor;
        out.node->accept(boundsVisitor);
        const osg::BoundingBox& box = boundsVisitor.getBoundingBox();
        const float modelSpan = std::max(box.xMax() - box.xMin(),
                                 std::max(box.yMax() - box.yMin(), box.zMax() - box.zMin()));
        out.scale = targetSpan / modelSpan;
        out.baseOffset = (0.0f - box.zMin()) * out.scale;
        return true;
    }

    // 由“位置 + 当地天顶方向 + 前进方向”生成模型矩阵：
    // 模型 +Z（机背）对齐天顶，模型 −Y（机头）对齐前进方向。
    // OSG 行向量约定：矩阵每一行是模型局部轴在父坐标系中的像，行 0 = 行 1 × 行 2 保持右手系。
    osg::Matrix aircraftMatrix(const AircraftModel& model,
                               const osg::Vec3& position,
                               const osg::Vec3& up,
                               const osg::Vec3& forward)
    {
        const osg::Vec3 row2 = up;
        const osg::Vec3 row1 = -forward;      // 模型 +Y = −前进方向（机头在 −Y）
        const osg::Vec3 row0 = row1 ^ row2;

        osg::Matrix localToParent;
        localToParent(0, 0) = row0.x(); localToParent(0, 1) = row0.y(); localToParent(0, 2) = row0.z();
        localToParent(1, 0) = row1.x(); localToParent(1, 1) = row1.y(); localToParent(1, 2) = row1.z();
        localToParent(2, 0) = row2.x(); localToParent(2, 1) = row2.y(); localToParent(2, 2) = row2.z();
        localToParent(3, 3) = 1.0;

        osg::Matrix transform = osg::Matrix::scale(model.scale, model.scale, model.scale) * localToParent;
        transform.setTrans(position);
        return transform;
    }

    // 某经度处沿纬线向东的单位切向量
    osg::Vec3 eastTangentAtLongitude(double longitudeDeg)
    {
        const float angle = osg::PI + osg::DegreesToRadians(static_cast<float>(longitudeDeg));
        return osg::Vec3(-std::sin(angle), std::cos(angle), 0.0f);
    }

    // ---------- 北京地表的静态飞机 ----------
    // 按经纬度求出球面单位法线定位置；飞机“向上”(模型 +Z) 对齐当地法线，机头(模型 −Y) 沿当地正东；
    // 飞机作为地球自转节点的后代，相对地面静止，随地球自转，并随地球整体公转。
    osg::ref_ptr<osg::MatrixTransform> createBeijingAircraft()
    {
        AircraftModel model;
        if (!loadAircraftModel("assets/cessna.osg", AIRCRAFT_WING_SPAN, model))
        {
            return 0;
        }

        const osg::Vec3 normal = unitNormalFromLatLon(static_cast<float>(BEIJING_LATITUDE_DEG),
                                                      static_cast<float>(BEIJING_LONGITUDE_DEG));
        const osg::Vec3 east = eastTangentAtLongitude(BEIJING_LONGITUDE_DEG);

        // 起落架最低点沿法线贴到地表：模型原点距球心 = 半径 + baseOffset
        const osg::Vec3 position = normal * (EARTH_RADIUS + model.baseOffset);

        osg::ref_ptr<osg::MatrixTransform> aircraft = new osg::MatrixTransform;
        aircraft->setName("BeijingAircraft");
        aircraft->setMatrix(aircraftMatrix(model, position, normal, east));
        aircraft->addChild(model.node.get());
        return aircraft;
    }

    // ---------- 归一化经度到 [-180, 180) ----------
    double normalizeLongitude(double lon)
    {
        lon = std::fmod(lon + 180.0, 360.0);
        if (lon < 0.0)
        {
            lon += 360.0;
        }
        return lon - 180.0;
    }

    // ---------- 固定纬度航线上的球面位置（地球本地坐标系） ----------
    osg::Vec3 routePositionAt(double latitudeDeg, double longitudeDeg, double radius)
    {
        return unitNormalFromLatLon(static_cast<float>(latitudeDeg),
                                    static_cast<float>(longitudeDeg)) * static_cast<float>(radius);
    }

    // ---------- 航迹 / 航线显示常量 ----------
    const int ROUTE_LINE_SEGMENTS = 240;  // 航线示意线采样点数

    // ---------- 多机配色（按飞机编号循环） ----------
    osg::Vec4 aircraftColor(int aircraftId)
    {
        static const osg::Vec4 palette[] = {
            osg::Vec4(1.00f, 0.62f, 0.15f, 1.0f),  // 橙（与原单机拖尾一致）
            osg::Vec4(0.25f, 0.80f, 1.00f, 1.0f),  // 青
            osg::Vec4(1.00f, 0.35f, 0.65f, 1.0f),  // 粉
            osg::Vec4(0.45f, 0.95f, 0.45f, 1.0f),  // 绿
            osg::Vec4(0.95f, 0.85f, 0.25f, 1.0f),  // 黄
            osg::Vec4(0.70f, 0.55f, 1.00f, 1.0f),  // 紫
            osg::Vec4(0.20f, 0.95f, 0.85f, 1.0f),  // 蓝绿
            osg::Vec4(1.00f, 0.50f, 0.50f, 1.0f)   // 红
        };
        const int n = static_cast<int>(sizeof(palette) / sizeof(palette[0]));
        return palette[(aircraftId - 1) % n];
    }

    // ---------- 一架飞机的默认配置 ----------
    // 速度 / 高度取默认值；单航路点 = 绕该纬度圈向东循环（与原单机行为一致）；
    // 多架飞机按编号错开起始经度（每架相差 60°），避免初始全叠在同一位置。
    OsgBridgeAircraftConfig defaultAircraftConfig(int aircraftId)
    {
        OsgBridgeAircraftConfig cfg;
        std::memset(&cfg, 0, sizeof(cfg));
        cfg.speed = OSGB_DEFAULT_SPEED;
        cfg.altitude = OSGB_DEFAULT_ALTITUDE;
        cfg.trailVisible = 1;
        cfg.waypointCount = 1;
        const int slot = (aircraftId - 1) % 6;
        cfg.waypoints[0].latitude = 0.0;
        cfg.waypoints[0].longitude = normalizeLongitude(60.0 * static_cast<double>(slot));
        return cfg;
    }

    // ---------- 飞机配置校验（界面与桥接共用同一套范围口径） ----------
    bool validateAircraftConfig(const OsgBridgeAircraftConfig& cfg, std::string& error)
    {
        if (!std::isfinite(cfg.speed) || cfg.speed < OSGB_SPEED_MIN || cfg.speed > OSGB_SPEED_MAX)
        {
            std::ostringstream oss;
            oss.setf(std::ios::fixed);
            oss.precision(2);
            oss << "飞行速度无效：必须在 " << OSGB_SPEED_MIN << " ~ " << OSGB_SPEED_MAX
                << " 场景单位/秒之间（当前值 " << cfg.speed << "）";
            error = oss.str();
            return false;
        }
        if (!std::isfinite(cfg.altitude) || cfg.altitude < OSGB_ALTITUDE_MIN || cfg.altitude > OSGB_ALTITUDE_MAX)
        {
            std::ostringstream oss;
            oss.setf(std::ios::fixed);
            oss.precision(2);
            oss << "巡航高度无效：必须在 " << OSGB_ALTITUDE_MIN << " ~ " << OSGB_ALTITUDE_MAX
                << " 场景单位（高于地表）之间（当前值 " << cfg.altitude << "）";
            error = oss.str();
            return false;
        }
        if (cfg.waypointCount < 1 || cfg.waypointCount > OSGB_MAX_WAYPOINTS)
        {
            std::ostringstream oss;
            oss << "航路点数量无效：必须在 1 ~ " << OSGB_MAX_WAYPOINTS << " 个之间（当前 " << cfg.waypointCount << " 个）";
            error = oss.str();
            return false;
        }
        double totalAngle = 0.0;
        for (int i = 0; i < cfg.waypointCount; ++i)
        {
            const OsgBridgeWaypoint& wp = cfg.waypoints[i];
            if (!std::isfinite(wp.latitude) || wp.latitude < OSGB_WAYPOINT_LAT_MIN || wp.latitude > OSGB_WAYPOINT_LAT_MAX)
            {
                std::ostringstream oss;
                oss.setf(std::ios::fixed);
                oss.precision(2);
                oss << "第 " << (i + 1) << " 个航路点纬度无效：必须在 " << OSGB_WAYPOINT_LAT_MIN
                    << " ~ " << OSGB_WAYPOINT_LAT_MAX << " 度之间（北纬为正，当前值 " << wp.latitude << "）";
                error = oss.str();
                return false;
            }
            if (!std::isfinite(wp.longitude) || wp.longitude < OSGB_WAYPOINT_LON_MIN || wp.longitude > OSGB_WAYPOINT_LON_MAX)
            {
                std::ostringstream oss;
                oss.setf(std::ios::fixed);
                oss.precision(2);
                oss << "第 " << (i + 1) << " 个航路点经度无效：必须在 " << OSGB_WAYPOINT_LON_MIN
                    << " ~ " << OSGB_WAYPOINT_LON_MAX << " 度之间（东经为正，当前值 " << wp.longitude << "）";
                error = oss.str();
                return false;
            }
        }
        if (cfg.waypointCount >= 2)
        {
            for (int i = 0; i < cfg.waypointCount; ++i)
            {
                const OsgBridgeWaypoint& a = cfg.waypoints[i];
                const OsgBridgeWaypoint& b = cfg.waypoints[(i + 1) % cfg.waypointCount];
                const osg::Vec3 na = unitNormalFromLatLon(static_cast<float>(a.latitude), static_cast<float>(a.longitude));
                const osg::Vec3 nb = unitNormalFromLatLon(static_cast<float>(b.latitude), static_cast<float>(b.longitude));
                totalAngle += std::atan2((na ^ nb).length(), na * nb);
            }
            if (totalAngle < 1e-6)
            {
                error = "航线无效：所有航路点重合，航线总长度为 0，请至少提供一个不同的航路点";
                return false;
            }
        }
        return true;
    }

    // ---------- 动态飞机：独立参数 + 独立航线（航路点闭环），所有飞机共用仿真时钟 ----------
    // 所有几何都位于地球本地坐标系（earthAxisAlignment 节点下），所以飞机与航迹天然随地球
    // 自转、倾斜和公转，无需额外补偿；每帧只需按仿真时间算出“航线进度 → 位置 + 朝向”即可。
    //
    // 航线表示：
    //   waypointCount == 1：绕该航路点纬度圈向东循环（进度以经度弧度计，一圈 2π）；
    //   waypointCount >= 2：按顺序沿大圆（球面线性插值）飞过各航路点，末点回到首点循环，
    //                       进度以球心角弧度计，总长为各段球心角之和。
    // 速度 / 高度 / 航路点均可运行时修改：速度或高度变化通过进度偏移保持当前位置不跳变；
    // 航路点变化后从新航线第一个航路点重新出发；每架飞机的配置、进度、航迹完全独立。
    class DynamicFlight : public osg::Referenced
    {
    public:
        DynamicFlight(int id, const OsgBridgeAircraftConfig& config, const osg::Vec4& color)
            : _id(id)
            , _config(config)
            , _color(color)
            , _orbitRadius(0.0)
            , _progressRate(0.0)
            , _periodSeconds(0.0)
            , _offsetAngle(0.0)
            , _lastTextTime(-1.0e9)
        {
            std::memset(&_route, 0, sizeof(_route));
            buildRouteCache();
            recompute();
        }

        bool create()
        {
            if (!loadAircraftModel("assets/cessna.osg", FLIGHT_AIRCRAFT_SPAN, _model))
            {
                return false;
            }

            _aircraft = new osg::MatrixTransform;
            _aircraft->setName("DynamicAircraft");
            _aircraft->addChild(_model.node.get());

            // 航线示意线：按当前航线均匀采样（单航路点=纬度圈；多航路点=大圆折线闭环）
            _routeVertices = new osg::Vec3Array(ROUTE_LINE_SEGMENTS);
            _routeVertices->setDataVariance(osg::Object::DYNAMIC);
            osg::ref_ptr<osg::Vec4Array> routeColors = new osg::Vec4Array;
            routeColors->push_back(osg::Vec4(_color.r(), _color.g(), _color.b(), ROUTE_RING_ALPHA));

            _routeGeometry = new osg::Geometry;
            _routeGeometry->setDataVariance(osg::Object::DYNAMIC);
            _routeGeometry->setVertexArray(_routeVertices.get());
            _routeGeometry->setColorArray(routeColors.get(), osg::Array::BIND_OVERALL);
            _routeGeometry->addPrimitiveSet(new osg::DrawArrays(osg::PrimitiveSet::LINE_LOOP, 0, ROUTE_LINE_SEGMENTS));

            _routeLine = new osg::Geode;
            _routeLine->setName("FlightRouteLine");
            _routeLine->addDrawable(_routeGeometry.get());

            osg::StateSet* routeSS = _routeLine->getOrCreateStateSet();
            routeSS->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
            routeSS->setMode(GL_BLEND, osg::StateAttribute::ON);
            routeSS->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA),
                                          osg::StateAttribute::ON);
            routeSS->setAttributeAndModes(new osg::LineWidth(1.5f), osg::StateAttribute::ON);
            routeSS->setRenderingHint(osg::StateSet::TRANSPARENT_BIN);

            // 航迹（拖尾）：一段折线，每帧改写顶点和颜色（尾部透明 → 机身处不透明）
            _trailVertices = new osg::Vec3Array(TRAIL_SEGMENTS + 1);
            _trailVertices->setDataVariance(osg::Object::DYNAMIC);
            _trailColors = new osg::Vec4Array(TRAIL_SEGMENTS + 1);
            _trailColors->setDataVariance(osg::Object::DYNAMIC);

            _trailGeometry = new osg::Geometry;
            _trailGeometry->setDataVariance(osg::Object::DYNAMIC);
            _trailGeometry->setVertexArray(_trailVertices.get());
            _trailGeometry->setColorArray(_trailColors.get(), osg::Array::BIND_PER_VERTEX);
            _trailGeometry->addPrimitiveSet(
                new osg::DrawArrays(osg::PrimitiveSet::LINE_STRIP, 0, TRAIL_SEGMENTS + 1));

            _trailGeode = new osg::Geode;
            _trailGeode->setName("FlightTrail");
            _trailGeode->addDrawable(_trailGeometry.get());

            osg::StateSet* trailSS = _trailGeode->getOrCreateStateSet();
            trailSS->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
            trailSS->setMode(GL_BLEND, osg::StateAttribute::ON);
            trailSS->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA),
                                          osg::StateAttribute::ON);
            trailSS->setAttributeAndModes(new osg::LineWidth(2.5f), osg::StateAttribute::ON);
            trailSS->setRenderingHint(osg::StateSet::TRANSPARENT_BIN);
            _trailGeode->setNodeMask(_config.trailVisible ? ~0u : 0u);

            update(0.0, 0);
            return true;
        }

        osg::MatrixTransform* aircraft() const { return _aircraft.get(); }
        osg::Geode* routeLine() const { return _routeLine.get(); }
        osg::Geode* trail() const { return _trailGeode.get(); }

        int id() const { return _id; }
        const OsgBridgeAircraftConfig& config() const { return _config; }
        double periodSeconds() const { return _periodSeconds; }

        // 从场景图中移除本架飞机的三个节点（删除飞机时调用）
        void detach(osg::Group* parent)
        {
            if (!parent)
            {
                return;
            }
            if (_aircraft.valid()) parent->removeChild(_aircraft.get());
            if (_routeLine.valid()) parent->removeChild(_routeLine.get());
            if (_trailGeode.valid()) parent->removeChild(_trailGeode.get());
        }

        // 复位：清除进度偏移，使仿真时间 0 时位于航线起点（第一个航路点）
        void resetPhase()
        {
            _offsetAngle = 0.0;
            _lastTextTime = -1.0e9;
        }

        // 强制下一帧刷新 HUD 状态文字（切换选中飞机后调用，暂停在 0 秒时也能立即更新）
        void invalidateStatusText()
        {
            _lastTextTime = -1.0e9;
        }

        // 应用新配置（调用方已完成范围校验）：速度/高度变化保持当前位置，航路点变化回到新航线起点
        void setConfig(const OsgBridgeAircraftConfig& config, double currentTime)
        {
            if (!_aircraft)
            {
                return;
            }
            const double oldProgress = progressAt(currentTime);
            const double oldAltitude = _config.altitude;
            const bool routeChanged = routeDiffers(_config, config);

            _config = config;
            if (routeChanged)
            {
                buildRouteCache();
                recompute();
                // 新航线：当前时刻的进度归零 → 位于第一个航路点，随后按新速度前进
                _offsetAngle = wrapAngle(-_progressRate * currentTime, _route.totalAngle);
            }
            else
            {
                recompute();
                // 航线不变：把当前进度保持到新速度/新高度对应的参数下
                _offsetAngle = wrapAngle(oldProgress - _progressRate * currentTime, _route.totalAngle);
            }

            if (routeChanged || std::fabs(oldAltitude - _config.altitude) > 1e-9)
            {
                writeRouteLine();
            }
            if (_trailGeode.valid())
            {
                _trailGeode->setNodeMask(_config.trailVisible ? ~0u : 0u);
            }
            _lastTextTime = -1.0e9;
            update(currentTime, 0);
        }

        void setTrailVisible(bool visible)
        {
            _config.trailVisible = visible ? 1 : 0;
            if (_trailGeode.valid())
            {
                _trailGeode->setNodeMask(visible ? ~0u : 0u);
            }
        }

        // 仿真时间 t 时的航线进度角（弧度，[0, totalAngle)）
        double progressAt(double t) const
        {
            return wrapAngle(_offsetAngle + _progressRate * t, _route.totalAngle);
        }

        // 航线进度 → 球面法线 + 前进方向（全部为地球本地坐标系；可选输出经纬度）
        void positionAt(double progress, osg::Vec3& outNormal, osg::Vec3& outForward,
                        double* outLatDeg = nullptr, double* outLonDeg = nullptr) const
        {
            if (_route.single)
            {
                const double lonDeg = normalizeLongitude(_route.singleLonDeg +
                                                         osg::RadiansToDegrees(progress));
                outNormal = unitNormalFromLatLon(static_cast<float>(_route.singleLatDeg),
                                                 static_cast<float>(lonDeg));
                outForward = eastTangentAtLongitude(lonDeg);
                if (outLatDeg) *outLatDeg = _route.singleLatDeg;
                if (outLonDeg) *outLonDeg = lonDeg;
                return;
            }

            double p = wrapAngle(progress, _route.totalAngle);
            int seg = -1;
            for (int k = 0; k < _route.count; ++k)
            {
                if (_route.segAngle[k] <= 1e-12)
                {
                    continue;
                }
                seg = k;
                if (p < _route.segAngle[k])
                {
                    break;
                }
                p -= _route.segAngle[k];
            }
            if (seg < 0)
            {
                outNormal = _route.normals[0];
                outForward = eastTangentAtLongitude(_route.waypointLon[0]);
                if (outLatDeg) *outLatDeg = _route.waypointLat[0];
                if (outLonDeg) *outLonDeg = _route.waypointLon[0];
                return;
            }

            const int next = (seg + 1) % _route.count;
            const osg::Vec3& a = _route.normals[seg];
            const osg::Vec3& b = _route.normals[next];
            const double theta = _route.segAngle[seg];
            double ang = p;
            if (ang < 0.0) ang = 0.0;
            // 避免落在段末正相切导致前向向量退化（夹角 180° 时相切仍可算，这里保守取极小偏移）
            const double maxAng = theta * (1.0 - 1e-9);
            if (ang > maxAng) ang = maxAng;

            osg::Vec3 n;
            if (theta > 1e-9)
            {
                const double s = std::sin(theta);
                const double w1 = std::sin(theta - ang) / s;
                const double w2 = std::sin(ang) / s;
                n = a * static_cast<float>(w1) + b * static_cast<float>(w2);
                n.normalize();
            }
            else
            {
                n = a;
            }

            // 大圆切向：从当前点指向下一航路点的切线方向
            osg::Vec3 f = b - n * (n * b);
            if (f.length2() < 1e-12f)
            {
                // 退化兜底：使用段内已知非退化方向
                const osg::Vec3 fallback = b * static_cast<float>(std::cos(theta)) - a;
                f = fallback - n * (n * fallback);
                if (f.length2() < 1e-12f)
                {
                    const double lonDeg = normalizeLongitude(
                        osg::RadiansToDegrees(std::atan2(n.y(), n.x()) - osg::PI));
                    f = eastTangentAtLongitude(lonDeg);
                }
            }
            f.normalize();

            outNormal = n;
            outForward = f;
            if (outLatDeg || outLonDeg)
            {
                const double latDeg = osg::RadiansToDegrees(
                    std::asin(std::max(-1.0f, std::min(1.0f, n.z()))));
                const double lonDeg = normalizeLongitude(
                    osg::RadiansToDegrees(std::atan2(n.y(), n.x()) - osg::PI));
                if (outLatDeg) *outLatDeg = latDeg;
                if (outLonDeg) *outLonDeg = lonDeg;
            }
        }

        // 读取运行时状态（配置 + 当前经纬度 / 航向 / 周期）
        void fillStatus(double t, OsgBridgeAircraftStatus* out) const
        {
            if (!out)
            {
                return;
            }
            std::memset(out, 0, sizeof(*out));
            out->id = _id;
            out->speed = _config.speed;
            out->altitude = _config.altitude;
            out->trailVisible = _config.trailVisible ? 1 : 0;
            out->waypointCount = _config.waypointCount;
            for (int i = 0; i < _config.waypointCount; ++i)
            {
                out->waypoints[i] = _config.waypoints[i];
            }
            out->period = _periodSeconds;
            if (_aircraft.valid())
            {
                const double progress = progressAt(t);
                osg::Vec3 normal, forward;
                double latDeg = 0.0, lonDeg = 0.0;
                positionAt(progress, normal, forward, &latDeg, &lonDeg);
                out->latitude = latDeg;
                out->longitude = lonDeg;
                out->heading = bearingDeg(normal, forward);
            }
        }

        // 每帧调用：按仿真时间 t（秒）更新飞机位姿、航迹和（选中飞机的）HUD 状态文字
        void update(double t, osgText::Text* statusText)
        {
            if (!_aircraft)
            {
                return;
            }

            const double progress = progressAt(t);
            osg::Vec3 normal, forward;
            double latDeg = 0.0, lonDeg = 0.0;
            positionAt(progress, normal, forward, &latDeg, &lonDeg);

            const osg::Vec3 position = normal * static_cast<float>(_orbitRadius);
            _aircraft->setMatrix(aircraftMatrix(_model, position, normal, forward));

            // 航迹：航线进度方向上“身后”一段（角度长度固定，过长航线按半圈截断）
            const double trailAngle = std::min(0.90, _route.totalAngle * 0.5);
            for (int i = 0; i <= TRAIL_SEGMENTS; ++i)
            {
                const double f = static_cast<double>(i) / static_cast<double>(TRAIL_SEGMENTS);
                osg::Vec3 trailNormal, trailForward;
                positionAt(progress - trailAngle * (1.0 - f), trailNormal, trailForward);
                (*_trailVertices)[i] = trailNormal * static_cast<float>(_orbitRadius + 0.004);
                (*_trailColors)[i] = osg::Vec4(_color.r(), _color.g(), _color.b(),
                                               static_cast<float>(0.03 + 0.97 * f * f));
            }
            _trailVertices->dirty();
            _trailColors->dirty();
            _trailGeometry->dirtyBound();
            _trailGeometry->dirtyDisplayList();

            // 状态文字每 0.1 秒刷新一次（避免每帧都重新排版文字）
            if (statusText && (t - _lastTextTime >= 0.1 || t < _lastTextTime))
            {
                _lastTextTime = t;

                const double heading = bearingDeg(normal, forward);
                const char* latHemisphere = latDeg >= 0.0 ? "N" : "S";
                const char* lonHemisphere = lonDeg >= 0.0 ? "E" : "W";

                std::ostringstream oss;
                oss.setf(std::ios::fixed);
                oss.precision(2);
                oss << "Aircraft #" << _id << " - "
                    << (_config.waypointCount == 1 ? "latitude-circle route" : "waypoint loop route")
                    << " (" << _config.waypointCount << " waypoint" << (_config.waypointCount == 1 ? "" : "s") << ")\n"
                    << "Speed: " << _config.speed << " unit/s    "
                    << "Altitude: " << _config.altitude << " above surface    "
                    << "Period: " << _periodSeconds << " s\n"
                    << "Latitude: " << std::fabs(latDeg) << " " << latHemisphere << "    "
                    << "Longitude: " << std::fabs(lonDeg) << " " << lonHemisphere << "    "
                    << "Heading: " << heading;
                statusText->setText(oss.str());
            }
        }

        // 计算某时刻前进方向相对正北的方位角（度，正北 0、正东 90）
        static double bearingDeg(const osg::Vec3& normal, const osg::Vec3& forward)
        {
            const float angle = std::atan2(normal.y(), normal.x()); // = π + 经度
            const osg::Vec3 east(-std::sin(angle), std::cos(angle), 0.0f);
            osg::Vec3 north = osg::Vec3(0.0f, 0.0f, 1.0f) - normal * normal.z();
            if (north.length2() > 1e-12f)
            {
                north.normalize();
            }
            const double e = forward * east;
            const double n = forward * north;
            double deg = osg::RadiansToDegrees(std::atan2(e, n));
            if (deg < 0.0)
            {
                deg += 360.0;
            }
            return deg;
        }

    private:
        struct RouteCache
        {
            int    count;
            bool   single;
            double singleLatDeg;
            double singleLonDeg;
            float  waypointLat[OSGB_MAX_WAYPOINTS];
            float  waypointLon[OSGB_MAX_WAYPOINTS];
            osg::Vec3 normals[OSGB_MAX_WAYPOINTS];
            double segAngle[OSGB_MAX_WAYPOINTS];
            double totalAngle;
        };

        static double wrapAngle(double value, double period)
        {
            if (period <= 1e-12)
            {
                return 0.0;
            }
            value = std::fmod(value, period);
            if (value < 0.0)
            {
                value += period;
            }
            return value;
        }

        static bool routeDiffers(const OsgBridgeAircraftConfig& a, const OsgBridgeAircraftConfig& b)
        {
            if (a.waypointCount != b.waypointCount)
            {
                return true;
            }
            for (int i = 0; i < a.waypointCount; ++i)
            {
                if (std::fabs(a.waypoints[i].latitude - b.waypoints[i].latitude) > 1e-9 ||
                    std::fabs(a.waypoints[i].longitude - b.waypoints[i].longitude) > 1e-9)
                {
                    return true;
                }
            }
            return false;
        }

        // 按当前航路点重建航线几何缓存（与高度、速度无关，只依赖经纬度）
        void buildRouteCache()
        {
            std::memset(&_route, 0, sizeof(_route));
            _route.count = _config.waypointCount;
            _route.single = (_config.waypointCount == 1);
            if (_route.single)
            {
                _route.singleLatDeg = _config.waypoints[0].latitude;
                _route.singleLonDeg = _config.waypoints[0].longitude;
                _route.waypointLat[0] = static_cast<float>(_config.waypoints[0].latitude);
                _route.waypointLon[0] = static_cast<float>(_config.waypoints[0].longitude);
                _route.normals[0] = unitNormalFromLatLon(_route.waypointLat[0], _route.waypointLon[0]);
                _route.totalAngle = 2.0 * osg::PI;
                return;
            }
            for (int i = 0; i < _route.count; ++i)
            {
                _route.waypointLat[i] = static_cast<float>(_config.waypoints[i].latitude);
                _route.waypointLon[i] = static_cast<float>(_config.waypoints[i].longitude);
                _route.normals[i] = unitNormalFromLatLon(_route.waypointLat[i], _route.waypointLon[i]);
            }
            double total = 0.0;
            for (int i = 0; i < _route.count; ++i)
            {
                const osg::Vec3& a = _route.normals[i];
                const osg::Vec3& b = _route.normals[(i + 1) % _route.count];
                const double angle = std::atan2((a ^ b).length(), a * b);
                _route.segAngle[i] = angle;
                total += angle;
            }
            _route.totalAngle = total > 1e-9 ? total : 2.0 * osg::PI;
        }

        // 按当前参数重算轨道半径、航线进度速度与周期
        void recompute()
        {
            _orbitRadius = static_cast<double>(EARTH_RADIUS) + _config.altitude;
            double radiusForAngle = _orbitRadius;
            if (_route.single)
            {
                // 沿纬度圈飞行：每弧度经度对应的弧长 = R × cos(纬度)
                const double cosLat = std::max(0.01, std::cos(osg::DegreesToRadians(_route.singleLatDeg)));
                radiusForAngle *= cosLat;
            }
            _progressRate = _config.speed / radiusForAngle;    // 航线进度角速度（弧度/秒）
            _periodSeconds = _route.totalAngle / _progressRate; // 绕航线一圈时间（秒）
        }

        // 把当前高度下的航线示意线顶点写进数组
        void writeRouteLine()
        {
            if (!_routeVertices.valid())
            {
                return;
            }
            for (int i = 0; i < ROUTE_LINE_SEGMENTS; ++i)
            {
                const double progress = _route.totalAngle *
                    static_cast<double>(i) / static_cast<double>(ROUTE_LINE_SEGMENTS);
                osg::Vec3 normal, forward;
                positionAt(progress, normal, forward);
                (*_routeVertices)[i] = normal * static_cast<float>(_orbitRadius);
            }
            _routeVertices->dirty();
            _routeGeometry->dirtyBound();
            _routeGeometry->dirtyDisplayList();
        }

        int _id;
        OsgBridgeAircraftConfig _config;
        osg::Vec4 _color;
        RouteCache _route;
        AircraftModel _model;

        double _orbitRadius;     // 飞机到地心的距离 = 地球半径 + 巡航高度
        double _progressRate;    // 航线进度角速度（弧度/秒）
        double _periodSeconds;   // 绕航线一圈所需时间（秒）
        double _offsetAngle;     // 进度相位偏移（弧度），用于修改参数时保持位置连续
        double _lastTextTime;

        osg::ref_ptr<osg::MatrixTransform> _aircraft;
        osg::ref_ptr<osg::Geode> _routeLine;
        osg::ref_ptr<osg::Geometry> _routeGeometry;
        osg::ref_ptr<osg::Vec3Array> _routeVertices;
        osg::ref_ptr<osg::Geode> _trailGeode;
        osg::ref_ptr<osg::Geometry> _trailGeometry;
        osg::ref_ptr<osg::Vec3Array> _trailVertices;
        osg::ref_ptr<osg::Vec4Array> _trailColors;
    };

    // 多架飞机的集合与当前选中对象（由动画回调与 C 接口共享）
    struct FlightFleet
    {
        std::map<int, osg::ref_ptr<DynamicFlight> > flights;
        int selectedId = 0;
    };

    // ---------- 轨道示意圆环（位于 XZ 平面） ----------
    osg::ref_ptr<osg::Geode> createOrbitRing(float radius, const osg::Vec4& color, int segments = 160)
    {
        osg::ref_ptr<osg::Vec3Array> vertices = new osg::Vec3Array;
        for (int i = 0; i < segments; ++i)
        {
            const float angle = static_cast<float>(i) * 2.0f * static_cast<float>(osg::PI) / static_cast<float>(segments);
            vertices->push_back(osg::Vec3(radius * std::cos(angle), 0.0f, radius * std::sin(angle)));
        }

        osg::ref_ptr<osg::Vec4Array> colors = new osg::Vec4Array;
        colors->push_back(color);

        osg::ref_ptr<osg::Geometry> geometry = new osg::Geometry;
        geometry->setVertexArray(vertices.get());
        geometry->setColorArray(colors.get(), osg::Array::BIND_OVERALL);
        geometry->addPrimitiveSet(new osg::DrawArrays(osg::PrimitiveSet::LINE_LOOP, 0, segments));

        osg::ref_ptr<osg::Geode> geode = new osg::Geode;
        geode->addDrawable(geometry.get());

        osg::StateSet* stateset = geode->getOrCreateStateSet();
        stateset->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
        stateset->setMode(GL_BLEND, osg::StateAttribute::ON);
        stateset->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA),
                                       osg::StateAttribute::ON);
        stateset->setAttributeAndModes(new osg::LineWidth(1.0f), osg::StateAttribute::ON);
        stateset->setRenderingHint(osg::StateSet::TRANSPARENT_BIN);
        return geode;
    }

    // ---------- 动画回调：按仿真时间更新三个运动节点 ----------
    class SolarSystemUpdateCallback : public osg::NodeCallback
    {
    public:
        SolarSystemUpdateCallback(osg::MatrixTransform* earthOrbit,
                                  osg::MatrixTransform* earthSpin,
                                  osg::MatrixTransform* moonOrbit,
                                  osg::Uniform* earthSunLocalPosition,
                                  osg::Uniform* moonSunLocalPosition,
                                  FlightFleet* fleet,
                                  osgText::Text* statusText,
                                  SimClock* clock)
            : _earthOrbit(earthOrbit)
            , _earthSpin(earthSpin)
            , _moonOrbit(moonOrbit)
            , _earthSunLocalPosition(earthSunLocalPosition)
            , _moonSunLocalPosition(moonSunLocalPosition)
            , _fleet(fleet)
            , _statusText(statusText)
            , _clock(clock)
        {
        }

        virtual void operator()(osg::Node* node, osg::NodeVisitor* nv)
        {
            // 仿真时间由外部时钟决定（播放/暂停/复位由 Qt 界面控制），而不是系统帧时间
            const double t = _clock ? _clock->simTime : 0.0;

            // 地球绕太阳公转（带动整棵 earthSystem 子树，包括月球）
            const double earthOrbitAngle = t * 2.0 * osg::PI / EARTH_REVOLUTION_SECONDS;
            _earthOrbit->setMatrix(osg::Matrix::rotate(earthOrbitAngle, osg::Y_AXIS));

            // 地球绕自身（倾斜后的）地轴自转
            const double earthSpinAngle = t * 2.0 * osg::PI / EARTH_ROTATION_SECONDS;
            _earthSpin->setMatrix(osg::Matrix::rotate(earthSpinAngle, osg::Y_AXIS));

            // 月球绕地球公转（相对地球系统坐标系）
            const double moonOrbitAngle = t * 2.0 * osg::PI / MOON_REVOLUTION_SECONDS;
            _moonOrbit->setMatrix(osg::Matrix::rotate(moonOrbitAngle, osg::Y_AXIS));

            // 多架飞机各自按独立配置沿各自航线飞行；HUD 只显示当前选中飞机
            if (_fleet)
            {
                for (std::map<int, osg::ref_ptr<DynamicFlight> >::iterator it = _fleet->flights.begin();
                     it != _fleet->flights.end(); ++it)
                {
                    osgText::Text* text = (it->first == _fleet->selectedId) ? _statusText.get() : 0;
                    it->second->update(t, text);
                }
            }

            // 太阳位于世界坐标原点。把太阳位置变换到地球/月球的局部坐标系，
            // 着色器用它计算每个像素的入射方向，从而亮面永远朝向太阳。
            // OSG 使用行向量约定：world = 子节点矩阵 * 父节点矩阵（先做子变换）
            const osg::Vec3 sunWorldPosition(0.0f, 0.0f, 0.0f);
            const osg::Matrix earthWorldMatrix =
                earthAxisAlignmentMatrix() *
                osg::Matrix::rotate(earthSpinAngle, osg::Y_AXIS) *
                osg::Matrix::rotate(osg::DegreesToRadians(EARTH_AXIAL_TILT_DEG), osg::Z_AXIS) *
                osg::Matrix::translate(EARTH_ORBIT_RADIUS, 0.0, 0.0) *
                osg::Matrix::rotate(earthOrbitAngle, osg::Y_AXIS);
            // 注意：OSG 点是行向量，世界→局部要写 worldPos * inverse(worldMatrix)
            const osg::Matrix earthWorldInverse = osg::Matrix::inverse(earthWorldMatrix);
            const osg::Vec3 sunInEarthLocal = sunWorldPosition * earthWorldInverse;
            _earthSunLocalPosition->set(sunInEarthLocal);

            const osg::Matrix moonWorldMatrix =
                osg::Matrix::translate(MOON_ORBIT_RADIUS, 0.0, 0.0) *
                osg::Matrix::rotate(moonOrbitAngle, osg::Y_AXIS) *
                osg::Matrix::translate(EARTH_ORBIT_RADIUS, 0.0, 0.0) *
                osg::Matrix::rotate(earthOrbitAngle, osg::Y_AXIS);
            const osg::Matrix moonWorldInverse = osg::Matrix::inverse(moonWorldMatrix);
            const osg::Vec3 sunInMoonLocal = sunWorldPosition * moonWorldInverse;
            _moonSunLocalPosition->set(sunInMoonLocal);

            traverse(node, nv);
        }

    private:
        osg::ref_ptr<osg::MatrixTransform> _earthOrbit;
        osg::ref_ptr<osg::MatrixTransform> _earthSpin;
        osg::ref_ptr<osg::MatrixTransform> _moonOrbit;
        osg::ref_ptr<osg::Uniform> _earthSunLocalPosition;
        osg::ref_ptr<osg::Uniform> _moonSunLocalPosition;
        FlightFleet* _fleet = nullptr;
        osg::ref_ptr<osgText::Text> _statusText;
        SimClock* _clock = nullptr;
    };

    // ---------- 屏幕状态文字（HUD：正交投影相机，叠加在整个场景之上） ----------
    osg::ref_ptr<osg::Camera> createStatusHud(osg::ref_ptr<osgText::Text>& outText,
                                              osg::ref_ptr<osg::Camera>& outHud,
                                              int width, int height)
    {
        osg::ref_ptr<osgText::Text> text = new osgText::Text;
        text->setFont(""); // 空字符串使用 OSG 内置默认字体，不依赖字体文件和 FreeType 插件
        text->setCharacterSize(17.0f);
        text->setColor(osg::Vec4(0.95f, 0.95f, 0.88f, 1.0f));
        text->setAlignment(osgText::Text::LEFT_TOP);
        text->setPosition(osg::Vec3(18.0f, static_cast<float>(height) - 16.0f, 0.0f));
        text->setDataVariance(osg::Object::DYNAMIC);
        text->setBackdropType(osgText::Text::OUTLINE);
        text->setBackdropColor(osg::Vec4(0.0f, 0.0f, 0.0f, 1.0f));
        text->setBackdropOffset(0.06f);
        text->setText(NO_AIRCRAFT_HUD_TEXT);

        osg::ref_ptr<osg::Geode> geode = new osg::Geode;
        geode->setName("StatusText");
        geode->addDrawable(text.get());

        osg::StateSet* stateset = geode->getOrCreateStateSet();
        stateset->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
        stateset->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF);
        stateset->setMode(GL_BLEND, osg::StateAttribute::ON);

        osg::ref_ptr<osg::Camera> hud = new osg::Camera;
        hud->setName("StatusHud");
        // 像素坐标系：x 向右、y 向上，范围 (0,0) ~ (width, height)，窗口缩放时更新
        hud->setProjectionMatrix(osg::Matrix::ortho2D(0.0, width, 0.0, height));
        hud->setReferenceFrame(osg::Transform::ABSOLUTE_RF);
        hud->setViewMatrix(osg::Matrix::identity());
        hud->setClearMask(GL_DEPTH_BUFFER_BIT); // 只清深度，不清除已画好的场景颜色
        hud->setRenderOrder(osg::Camera::POST_RENDER); // 最后绘制，盖在场景上面
        hud->setAllowEventFocus(false);
        hud->getOrCreateStateSet()->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
        hud->addChild(geode.get());

        outText = text;
        outHud = hud;
        return hud;
    }

    // ---------- 组装整个场景图 ----------
    osg::ref_ptr<osg::Group> createSolarSystem(osg::ref_ptr<osgText::Text>& outStatusText,
                                               osg::ref_ptr<osg::Camera>& outHudCamera,
                                               FlightFleet* fleet,
                                               osg::ref_ptr<osg::Group>& outAircraftGroup,
                                               SimClock* clock,
                                               int width, int height)
    {
        osg::ref_ptr<osg::Group> root = new osg::Group;
        root->setName("SolarSystemRoot");

        // 全局开启光照，太阳/星空等不需要光照的节点在各自状态集里关闭
        root->getOrCreateStateSet()->setMode(GL_LIGHTING, osg::StateAttribute::ON);

        // 太阳 + 点光源
        root->addChild(createSun());
        root->addChild(createSunLight());

        // 地球公转轨道示意
        root->addChild(createOrbitRing(EARTH_ORBIT_RADIUS, osg::Vec4(0.35f, 0.45f, 0.70f, 0.45f)));

        // 地球公转节点
        osg::ref_ptr<osg::MatrixTransform> earthOrbit = new osg::MatrixTransform;
        earthOrbit->setName("EarthOrbit");
        root->addChild(earthOrbit.get());

        // 地球系统：沿公转半径平移到轨道上；地球和月球都是它的后代
        osg::ref_ptr<osg::PositionAttitudeTransform> earthSystem = new osg::PositionAttitudeTransform;
        earthSystem->setName("EarthSystem");
        earthSystem->setPosition(osg::Vec3(EARTH_ORBIT_RADIUS, 0.0f, 0.0f));
        earthOrbit->addChild(earthSystem.get());

        // 地轴倾角
        osg::ref_ptr<osg::MatrixTransform> earthTilt = new osg::MatrixTransform;
        earthTilt->setName("EarthAxisTilt");
        earthTilt->setMatrix(osg::Matrix::rotate(osg::DegreesToRadians(EARTH_AXIAL_TILT_DEG), osg::Z_AXIS));
        earthSystem->addChild(earthTilt.get());

        // 地球自转节点：地球本体 + 地表飞机都挂在这里，随地球一起自转
        osg::ref_ptr<osg::MatrixTransform> earthSpin = new osg::MatrixTransform;
        earthSpin->setName("EarthSpin");
        earthTilt->addChild(earthSpin.get());

        // 固定旋转：把贴图球体的本地极轴 +Z 对齐到场景地轴 +Y，
        // 地球与地表飞机同挂在这个节点下，共享同一套经纬度/法线坐标系
        osg::ref_ptr<osg::MatrixTransform> earthAxisAlignment = new osg::MatrixTransform;
        earthAxisAlignment->setName("EarthAxisAlignment");
        earthAxisAlignment->setMatrix(earthAxisAlignmentMatrix());
        earthSpin->addChild(earthAxisAlignment.get());

        osg::ref_ptr<osg::Uniform> earthSunLocalPosition;
        earthAxisAlignment->addChild(createEarth(earthSunLocalPosition));

        // 北京地表的静态飞机：相对地面固定，随地球自转并随地球整体公转
        if (osg::ref_ptr<osg::MatrixTransform> aircraft = createBeijingAircraft())
        {
            earthAxisAlignment->addChild(aircraft.get());
        }

        // 动态飞机（多架）由桥接层按飞机编号统一增删，节点都挂在 earthAxisAlignment 下

        // 月球公转节点：挂在地球系统内部，随地球一起绕太阳公转
        osg::ref_ptr<osg::MatrixTransform> moonOrbit = new osg::MatrixTransform;
        moonOrbit->setName("MoonOrbit");
        earthSystem->addChild(moonOrbit.get());

        // 月球轨道示意 + 月球位置
        earthSystem->addChild(createOrbitRing(MOON_ORBIT_RADIUS, osg::Vec4(0.75f, 0.75f, 0.75f, 0.40f), 96));

        osg::ref_ptr<osg::PositionAttitudeTransform> moonPivot = new osg::PositionAttitudeTransform;
        moonPivot->setName("MoonPivot");
        moonPivot->setPosition(osg::Vec3(MOON_ORBIT_RADIUS, 0.0f, 0.0f));
        moonOrbit->addChild(moonPivot.get());
        osg::ref_ptr<osg::Uniform> moonSunLocalPosition;
        moonPivot->addChild(createMoon(moonSunLocalPosition));

        // 屏幕左上角状态文字（HUD）
        osg::ref_ptr<osgText::Text> statusText;
        osg::ref_ptr<osg::Camera> hudCamera;
        root->addChild(createStatusHud(statusText, hudCamera, width, height));

        // 统一驱动动画
        root->setUpdateCallback(new SolarSystemUpdateCallback(earthOrbit.get(), earthSpin.get(), moonOrbit.get(),
                                                              earthSunLocalPosition.get(),
                                                              moonSunLocalPosition.get(),
                                                              fleet,
                                                              statusText.get(),
                                                              clock));

        // 星空背景最后挂到 root，渲染顺序由 -1 的 render bin 控制
        root->addChild(createSkyDome());

        outStatusText = statusText;
        outHudCamera = hudCamera;
        outAircraftGroup = earthAxisAlignment.get();
        return root;
    }
}

// ============================================================================
// C 接口实现（供 MinGW Qt 程序调用；DLL 内部自建子窗口并用 OSG 渲染）
// ============================================================================
namespace
{
    // 把错误说明写入调用方缓冲区（UTF-8，保证以 '\0' 结尾）
    void copyErrorText(char* buf, int bufSize, const std::string& text)
    {
        if (!buf || bufSize <= 0)
        {
            return;
        }
        std::snprintf(buf, static_cast<size_t>(bufSize), "%s", text.c_str());
    }

    void clearErrorText(char* buf, int bufSize)
    {
        if (buf && bufSize > 0)
        {
            buf[0] = '\0';
        }
    }

    struct Bridge
    {
        HWND childHwnd = nullptr;
        osg::ref_ptr<osgViewer::Viewer> viewer;
        osg::ref_ptr<osg::GraphicsContext> gc;
        osg::ref_ptr<osg::Camera> hudCamera;
        osg::ref_ptr<osgText::Text> statusText;
        osg::ref_ptr<osg::Group> root;
        osg::ref_ptr<osg::Group> aircraftGroup;  // 所有飞机节点挂载点（earthAxisAlignment）
        FlightFleet fleet;                       // 多架飞机 + 当前选中编号
        SimClock clock;
        int state = OSGB_STATE_IDLE;
        int width = 0;
        int height = 0;
        double timeScale = 1.0;   // 调速倍率（仿真时间流速）
        // 飞机编号分配器已改为「取当前未占用的最小编号」（删除后编号可复用），不再需要递增计数器

        // ---------- 视角预设与平滑过渡状态 ----------
        int cameraPreset = OSGB_CAMERA_OVERVIEW;   // 当前视角；FREE 表示用户已手动接管，CUSTOM 表示通用参数化相机
        double cameraTransitionElapsed = 1.0e9;    // 过渡已进行时间（>= 时长表示过渡完成）
        double cameraTransitionDuration = 0.85;    // 过渡时长（秒，按真实时间推进，不受暂停/调速影响）
        osg::Vec3d camStartEye;                    // 切换预设瞬间的相机位姿（过渡起点）
        osg::Vec3d camStartCenter;
        osg::Vec3d camStartUp;

        // ---------- 通用参数化轨道相机（OSGB_CAMERA_CUSTOM）参数 ----------
        int cameraTarget = OSGB_CAMERA_TARGET_SUN;
        int cameraTrack = 1;
        int cameraReference = OSGB_CAMERA_REF_AUTO; // 方位参考 / 视线锁定：OSGB_CAMERA_REF_*
        double cameraDistance = OSGB_CAMERA_DEFAULT_DISTANCE_SUN;
        double cameraAzimuthDeg = OSGB_CAMERA_DEFAULT_AZIMUTH_DEG;
        double cameraElevationDeg = OSGB_CAMERA_DEFAULT_ELEVATION_DEG;
        osg::Vec3d customFrozenEye;                // 固定机位 / 目标不可用时的冻结位姿
        osg::Vec3d customFrozenCenter;
        osg::Vec3d customFrozenUp;

        std::chrono::steady_clock::time_point lastFrame;
    };

    DynamicFlight* selectedFlightOf(Bridge* b)
    {
        if (!b)
        {
            return 0;
        }
        std::map<int, osg::ref_ptr<DynamicFlight> >::iterator it = b->fleet.flights.find(b->fleet.selectedId);
        return it == b->fleet.flights.end() ? 0 : it->second.get();
    }

    // 分配飞机编号：取当前未占用的最小编号（1..OSGB_MAX_AIRCRAFT）。
    // 删除飞机后编号释放可复用；删空后再添加会从 #1 重新开始。
    int allocateAircraftId(const FlightFleet& fleet)
    {
        for (int id = 1; id <= OSGB_MAX_AIRCRAFT; ++id)
        {
            if (fleet.flights.find(id) == fleet.flights.end())
            {
                return id;
            }
        }
        return 0;
    }

    // 往场景里添加一架飞机：创建飞机子图 → 挂到 aircraftGroup → 存入集合
    bool addAircraftInternal(Bridge* b, const OsgBridgeAircraftConfig& cfg, int* outId, std::string& error)
    {
        if (!b || !b->aircraftGroup.valid())
        {
            error = "三维场景尚未就绪，无法添加飞机";
            return false;
        }
        if (static_cast<int>(b->fleet.flights.size()) >= OSGB_MAX_AIRCRAFT)
        {
            std::ostringstream oss;
            oss << "飞机数量已达上限（" << OSGB_MAX_AIRCRAFT << " 架），无法继续添加";
            error = oss.str();
            return false;
        }
        const int id = allocateAircraftId(b->fleet);
        if (id <= 0)
        {
            error = "没有可用的飞机编号，无法添加飞机";
            return false;
        }
        osg::ref_ptr<DynamicFlight> flight = new DynamicFlight(id, cfg, aircraftColor(id));
        if (!flight->create())
        {
            error = "动态飞机模型未加载成功，无法添加飞机（请检查 assets/cessna.osg）";
            return false;
        }
        b->aircraftGroup->addChild(flight->routeLine());
        b->aircraftGroup->addChild(flight->trail());
        b->aircraftGroup->addChild(flight->aircraft());
        flight->update(b->clock.simTime, 0);

        b->fleet.flights[id] = flight;
        if (b->fleet.selectedId == 0)
        {
            b->fleet.selectedId = id;
        }
        if (outId)
        {
            *outId = id;
        }
        return true;
    }

    // ---------- 相机与观察目标：每个预设的「相机位置 eye + 目标 center + 上方向 up」 ----------
    struct CameraPose
    {
        osg::Vec3d eye;
        osg::Vec3d center;
        osg::Vec3d up;
    };

    osg::Vec3d unitVector(const osg::Vec3d& v)
    {
        const double len = v.length();
        return len > 1e-12 ? v / len : v;
    }

    // 地球本地坐标系 → 世界坐标系的变换（与 SolarSystemUpdateCallback 中的 earthWorldMatrix 完全一致）
    osg::Matrix earthWorldMatrixAt(double t)
    {
        const double earthOrbitAngle = t * 2.0 * osg::PI / EARTH_REVOLUTION_SECONDS;
        const double earthSpinAngle = t * 2.0 * osg::PI / EARTH_ROTATION_SECONDS;
        return earthAxisAlignmentMatrix() *
               osg::Matrix::rotate(earthSpinAngle, osg::Y_AXIS) *
               osg::Matrix::rotate(osg::DegreesToRadians(EARTH_AXIAL_TILT_DEG), osg::Z_AXIS) *
               osg::Matrix::translate(EARTH_ORBIT_RADIUS, 0.0, 0.0) *
               osg::Matrix::rotate(earthOrbitAngle, osg::Y_AXIS);
    }

    // 计算某个预设在当前仿真时刻的相机位姿：
    //   OVERVIEW       目标 = 太阳（世界原点），固定斜上方俯视，覆盖半径 18 的地球公转轨道与地月系统
    //   EARTH_MOON     目标 = 地球中心；相机相对地球固定在「向阳侧偏上方」，完整收纳半径 3.4 的月球轨道
    //   EARTH_CLOSE    目标 = 地球中心；相机在向阳侧近距离（约 3.6 单位）俯视，地球占画面大部
    //   FOLLOW_AIRCRAFT 目标 = 当前选中飞机原点；相机位于飞机本地「后上方偏右」，上方向对齐飞机当地天顶
    CameraPose desiredCameraPose(int preset, double simTime, const DynamicFlight* flight)
    {
        const osg::Vec3d worldUp(0.0, 1.0, 0.0);
        CameraPose pose;

        switch (preset)
        {
        case OSGB_CAMERA_EARTH_MOON:
        {
            const osg::Matrix earthWorld = earthWorldMatrixAt(simTime);
            const osg::Vec3d earthPos = osg::Vec3d(0.0, 0.0, 0.0) * earthWorld;
            osg::Vec3d dirToSun = -earthPos;
            dirToSun.normalize();
            osg::Vec3d side = worldUp ^ dirToSun;
            side.normalize();

            pose.center = earthPos;
            pose.eye = earthPos + dirToSun * 9.0 + worldUp * 7.0 + side * 2.0; // 距地心约 11.6，半视野高约 4.8 > 月球轨道半径 3.4
            pose.up = worldUp;
            break;
        }
        case OSGB_CAMERA_EARTH_CLOSE:
        {
            const osg::Matrix earthWorld = earthWorldMatrixAt(simTime);
            const osg::Vec3d earthPos = osg::Vec3d(0.0, 0.0, 0.0) * earthWorld;
            osg::Vec3d dirToSun = -earthPos;
            dirToSun.normalize();
            osg::Vec3d side = worldUp ^ dirToSun;
            side.normalize();

            pose.center = earthPos;
            pose.eye = earthPos + dirToSun * 3.2 + worldUp * 1.5 + side * 0.8; // 距地心约 3.6，地球占画面约 3/4 高
            pose.up = worldUp;
            break;
        }
        case OSGB_CAMERA_FOLLOW_AIRCRAFT:
        {
            if (!flight)
            {
                pose.eye = osg::Vec3d(0.0, 26.0, 55.0);
                pose.center = osg::Vec3d(0.0, 0.0, 0.0);
                pose.up = worldUp;
                break;
            }

            // 按当前仿真时间取飞机沿自身航线的进度，得到本地法线与前进方向
            osg::Vec3 localNormal, localForward;
            flight->positionAt(flight->progressAt(simTime), localNormal, localForward);
            const double radius = static_cast<double>(EARTH_RADIUS) + flight->config().altitude;
            const osg::Vec3 localPos = localNormal * static_cast<float>(radius);

            const osg::Matrix earthWorld = earthWorldMatrixAt(simTime);
            const osg::Vec3d worldPos = osg::Vec3d(localPos.x(), localPos.y(), localPos.z()) * earthWorld;

            // 只取旋转部分把飞机本地的天顶 / 前进方向变换到世界坐标
            osg::Matrix rotationOnly = earthWorld;
            rotationOnly.setTrans(0.0, 0.0, 0.0);
            const osg::Vec3 localNormalD(localNormal.x(), localNormal.y(), localNormal.z());
            const osg::Vec3 localForwardD(localForward.x(), localForward.y(), localForward.z());
            const osg::Vec3d up = unitVector(localNormalD * rotationOnly);
            const osg::Vec3d forward = unitVector(localForwardD * rotationOnly);
            const osg::Vec3d side = unitVector(forward ^ up);

            pose.center = worldPos;
            pose.eye = worldPos + up * 0.50 - forward * 1.40 + side * 0.40; // 距飞机约 1.55，翼展 0.26 占画面约 1/5
            pose.up = up;
            break;
        }
        case OSGB_CAMERA_OVERVIEW:
        default:
            pose.eye = osg::Vec3d(0.0, 26.0, 55.0);   // 距原点约 60.8；垂直半视野约 25.2 > 18 + 3.4
            pose.center = osg::Vec3d(0.0, 0.0, 0.0);
            pose.up = worldUp;
            break;
        }
        return pose;
    }

    // 月球球心世界坐标（与 SolarSystemUpdateCallback 中 moonWorldMatrix 完全一致）
    osg::Vec3d moonWorldPositionAt(double simTime)
    {
        const double moonOrbitAngle = simTime * 2.0 * osg::PI / MOON_REVOLUTION_SECONDS;
        const double earthOrbitAngle = simTime * 2.0 * osg::PI / EARTH_REVOLUTION_SECONDS;
        const osg::Matrix m = osg::Matrix::translate(MOON_ORBIT_RADIUS, 0.0, 0.0) *
                              osg::Matrix::rotate(moonOrbitAngle, osg::Y_AXIS) *
                              osg::Matrix::translate(EARTH_ORBIT_RADIUS, 0.0, 0.0) *
                              osg::Matrix::rotate(earthOrbitAngle, osg::Y_AXIS);
        return osg::Vec3d(0.0, 0.0, 0.0) * m;
    }

    // 参考天体（用于视线锁定）的世界坐标：太阳 / 地球 / 月球
    bool referenceBodyPosition(int reference, double simTime, osg::Vec3d& out)
    {
        switch (reference)
        {
        case OSGB_CAMERA_REF_SUN:
            out = osg::Vec3d(0.0, 0.0, 0.0);
            return true;
        case OSGB_CAMERA_REF_EARTH:
            out = osg::Vec3d(0.0, 0.0, 0.0) * earthWorldMatrixAt(simTime);
            return true;
        case OSGB_CAMERA_REF_MOON:
            out = moonWorldPositionAt(simTime);
            return true;
        default:
            return false;
        }
    }

    // 通用参数化相机的目标状态：目标中心位置、相机上方向、基准方向（方位角 0° 的偏移方向）、目标半径
    //   reference == AUTO 时：太阳=+Z；地球/月球=目标指向太阳的方向（向阳侧）；飞机=机尾方向（-前进方向）
    //   reference 指定天体时（视线锁定）：基准方向 = 目标背向参考天体的方向（投影到与上方向垂直的平面），
    //   即方位角 0° 时相机在目标背后、镜头沿「目标 → 参考天体」看过去；每帧随参考天体方向重新计算。
    bool orbitTargetState(int target, int reference, double simTime, const DynamicFlight* flight,
                          osg::Vec3d& pos, osg::Vec3d& up, osg::Vec3d& baseDir, double& radius)
    {
        const osg::Vec3d worldUp(0.0, 1.0, 0.0);
        up = worldUp;
        switch (target)
        {
        case OSGB_CAMERA_TARGET_SUN:
            pos = osg::Vec3d(0.0, 0.0, 0.0);
            baseDir = osg::Vec3d(0.0, 0.0, 1.0);
            radius = SUN_RADIUS;
            break;
        case OSGB_CAMERA_TARGET_EARTH:
        {
            const osg::Matrix earthWorld = earthWorldMatrixAt(simTime);
            pos = osg::Vec3d(0.0, 0.0, 0.0) * earthWorld;
            baseDir = unitVector(-pos); // 地球 → 太阳
            radius = EARTH_RADIUS;
            break;
        }
        case OSGB_CAMERA_TARGET_MOON:
            pos = moonWorldPositionAt(simTime);
            baseDir = unitVector(-pos); // 月球 → 太阳
            radius = MOON_RADIUS;
            break;
        case OSGB_CAMERA_TARGET_AIRCRAFT:
        {
            if (!flight)
            {
                return false;
            }
            osg::Vec3 localNormal, localForward;
            flight->positionAt(flight->progressAt(simTime), localNormal, localForward);
            const double r = static_cast<double>(EARTH_RADIUS) + flight->config().altitude;
            const osg::Vec3 localPos = localNormal * static_cast<float>(r);

            const osg::Matrix earthWorld = earthWorldMatrixAt(simTime);
            pos = osg::Vec3d(localPos.x(), localPos.y(), localPos.z()) * earthWorld;

            osg::Matrix rotationOnly = earthWorld;
            rotationOnly.setTrans(0.0, 0.0, 0.0);
            const osg::Vec3 localNormalD(localNormal.x(), localNormal.y(), localNormal.z());
            const osg::Vec3 localForwardD(localForward.x(), localForward.y(), localForward.z());
            up = unitVector(localNormalD * rotationOnly);
            baseDir = -unitVector(localForwardD * rotationOnly); // 机尾方向
            radius = 0.20; // 飞机视觉半径估计（翼展约 0.26）
            break;
        }
        default:
            return false;
        }

        // 参考方向（视线锁定）：把基准方向改为目标背向参考天体的方向，使镜头沿「目标 → 参考天体」观察
        if (reference != OSGB_CAMERA_REF_AUTO)
        {
            osg::Vec3d refPos;
            if (!referenceBodyPosition(reference, simTime, refPos))
            {
                return false;
            }
            osg::Vec3d dir = refPos - pos;
            dir = dir - up * (dir * up); // 投影到垂直于上方向的平面，保证 side 向量不退化（如飞机→地球为竖直向下）
            const double len = dir.length();
            if (len < 1e-6)
            {
                return false; // 参考方向与相机上方向重合，无法建立水平基准
            }
            baseDir = -dir / len; // 方位角 0° = 相机在目标背向参考天体的一侧
        }
        return true;
    }

    // 由目标状态 + 球面参数（距离 / 方位角 / 俯仰角）计算机位
    CameraPose orbitCameraPose(int target, int reference, double simTime, const DynamicFlight* flight,
                               double distance, double azimuthDeg, double elevationDeg, bool* ok)
    {
        CameraPose pose;
        osg::Vec3d pos, up, baseDir;
        double radius = 0.0;
        if (!orbitTargetState(target, reference, simTime, flight, pos, up, baseDir, radius))
        {
            if (ok) *ok = false;
            pose.eye = osg::Vec3d(0.0, 26.0, 55.0);
            pose.center = osg::Vec3d(0.0, 0.0, 0.0);
            pose.up = osg::Vec3d(0.0, 1.0, 0.0);
            return pose;
        }
        const osg::Vec3d side = unitVector(up ^ baseDir);
        const double az = osg::DegreesToRadians(azimuthDeg);
        const double el = osg::DegreesToRadians(elevationDeg);
        const osg::Vec3d horizontal = baseDir * std::cos(az) + side * std::sin(az);
        const osg::Vec3d offset = (horizontal * std::cos(el) + up * std::sin(el)) * distance;
        pose.eye = pos + offset;
        pose.center = pos;
        pose.up = up;
        if (ok) *ok = true;
        return pose;
    }

    // 每帧更新相机：过渡期间把「切换瞬间位姿」插值到「当前时刻的预设位姿」，完成后直接锁定到预设位姿。
    // 预设位姿每帧按当前仿真时间重算，所以地球公转、月球运动、飞机移动时目标始终处在画面中心区域。
    void updateCamera(Bridge* b, double dt)
    {
        if (!b->viewer.valid() || b->cameraPreset < OSGB_CAMERA_OVERVIEW)
        {
            return; // 自由视角：完全交给 TrackballManipulator / 用户鼠标
        }
        osgGA::OrbitManipulator* manipulator =
            dynamic_cast<osgGA::OrbitManipulator*>(b->viewer->getCameraManipulator());
        if (!manipulator)
        {
            return;
        }

        CameraPose target;
        if (b->cameraPreset == OSGB_CAMERA_CUSTOM)
        {
            bool ok = false;
            if (b->cameraTrack != 0)
            {
                target = orbitCameraPose(b->cameraTarget, b->cameraReference, b->clock.simTime,
                                         selectedFlightOf(b), b->cameraDistance, b->cameraAzimuthDeg,
                                         b->cameraElevationDeg, &ok);
            }
            if (b->cameraTrack == 0 || !ok)
            {
                // 固定机位，或目标暂时不可用（例如飞机被删除）时保持最后冻结的位姿
                target.eye = b->customFrozenEye;
                target.center = b->customFrozenCenter;
                target.up = b->customFrozenUp;
            }
        }
        else
        {
            target = desiredCameraPose(b->cameraPreset, b->clock.simTime, selectedFlightOf(b));
        }

        double alpha = 1.0;
        if (b->cameraTransitionElapsed < b->cameraTransitionDuration)
        {
            b->cameraTransitionElapsed = std::min(b->cameraTransitionDuration, b->cameraTransitionElapsed + dt);
            const double u = b->cameraTransitionElapsed / b->cameraTransitionDuration;
            alpha = u * u * (3.0 - 2.0 * u); // smoothstep：缓入缓出
        }

        osg::Vec3d eye = target.eye;
        osg::Vec3d center = target.center;
        osg::Vec3d up = target.up;
        if (alpha < 1.0)
        {
            eye = b->camStartEye * (1.0 - alpha) + target.eye * alpha;
            center = b->camStartCenter * (1.0 - alpha) + target.center * alpha;

            // 上方向用四元数球面插值，避免起止方向接近相反时插值向量塌缩
            osg::Quat deltaUp;
            deltaUp.makeRotate(b->camStartUp, target.up);
            osg::Quat q;
            q.slerp(alpha, osg::Quat(), deltaUp);
            up = q * b->camStartUp;
        }
        manipulator->setTransformation(eye, center, up);
    }

    // 预设生效时，用户一旦主动操作视图就解除预设，交还自由轨道视角
    class PresetAwareTrackballManipulator : public osgGA::TrackballManipulator
    {
    public:
        int* presetFlag = nullptr;

        bool handle(const osgGA::GUIEventAdapter& ea, osgGA::GUIActionAdapter& us) override
        {
            const bool handled = osgGA::TrackballManipulator::handle(ea, us);
            if (handled && presetFlag && *presetFlag >= OSGB_CAMERA_OVERVIEW)
            {
                const int type = ea.getEventType();
                if (type == osgGA::GUIEventAdapter::PUSH ||
                    type == osgGA::GUIEventAdapter::DRAG ||
                    type == osgGA::GUIEventAdapter::SCROLL ||
                    type == osgGA::GUIEventAdapter::DOUBLECLICK ||
                    type == osgGA::GUIEventAdapter::KEYDOWN)
                {
                    *presetFlag = OSGB_CAMERA_FREE;
                }
            }
            return handled;
        }
    };

    LRESULT CALLBACK HostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    // 在 Qt 控件窗口内创建一个子窗口，OSG 的 GraphicsWindowWin32 会接管它（含鼠标/滚轮事件）
    HWND createHostWindow(HWND parent, int width, int height)
    {
        static ATOM atom = 0;
        HINSTANCE instance = GetModuleHandleW(nullptr);
        if (!atom)
        {
            WNDCLASSEXW wc;
            std::memset(&wc, 0, sizeof(wc));
            wc.cbSize = sizeof(wc);
            wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
            wc.lpfnWndProc = HostWndProc;
            wc.hInstance = instance;
            wc.lpszClassName = L"OsgBridgeHostWnd";
            atom = RegisterClassExW(&wc);
        }
        return CreateWindowExW(0, L"OsgBridgeHostWnd", L"",
                               WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                               0, 0, width, height, parent, nullptr, instance, nullptr);
    }

    // 更新相机视口、透视投影宽高比、HUD 正交投影与文字位置
    void applyViewport(Bridge* b, int width, int height)
    {
        if (!b || width <= 0 || height <= 0)
        {
            return;
        }
        b->width = width;
        b->height = height;
        if (b->viewer.valid() && b->viewer->getCamera())
        {
            osg::Camera* camera = b->viewer->getCamera();
            camera->setViewport(new osg::Viewport(0, 0, width, height));
            camera->setProjectionMatrixAsPerspective(
                45.0, static_cast<double>(width) / static_cast<double>(height), 0.5, 1000.0);
        }
        if (b->hudCamera.valid())
        {
            b->hudCamera->setProjectionMatrix(osg::Matrix::ortho2D(0.0, width, 0.0, height));
        }
        if (b->statusText.valid())
        {
            b->statusText->setPosition(osg::Vec3(18.0f, static_cast<float>(height) - 16.0f, 0.0f));
        }
    }
}

extern "C"
{
    void* __cdecl osgb_create(void* parentHwnd, int width, int height, const char* baseDir)
    {
        if (!parentHwnd || width <= 0 || height <= 0)
        {
            return nullptr;
        }
        g_baseDir = baseDir ? baseDir : ".";
        g_resourceErrors.clear(); // 每次初始化重新收集资源加载失败信息

        HWND child = createHostWindow(static_cast<HWND>(parentHwnd), width, height);
        if (!child)
        {
            return nullptr;
        }

        Bridge* b = new Bridge;
        b->childHwnd = child;
        b->width = width;
        b->height = height;

        // 把 OSG 的 OpenGL 上下文绑定到已有的子窗口上（installEventHandler 默认 true：接管鼠标/滚轮）
        osg::ref_ptr<osg::GraphicsContext::Traits> traits = new osg::GraphicsContext::Traits;
        traits->windowDecoration = false;
        traits->doubleBuffer = true;
        traits->sharedContext = nullptr;
        traits->x = 0;
        traits->y = 0;
        traits->width = width;
        traits->height = height;
        traits->inheritedWindowData = new osgViewer::GraphicsWindowWin32::WindowData(child);
        b->gc = osg::GraphicsContext::createGraphicsContext(traits.get());
        if (!b->gc.valid() || !b->gc->valid())
        {
            ::DestroyWindow(child);
            delete b;
            return nullptr;
        }

        b->viewer = new osgViewer::Viewer;
        b->viewer->setThreadingModel(osgViewer::ViewerBase::SingleThreaded);
        b->viewer->setKeyEventSetsDone(0);
        b->viewer->setQuitEventSetsDone(false);

        // 相机：默认停在「日地月整体」预设；TrackballManipulator 负责自由视角，预设生效时由 updateCamera 驱动位姿
        osg::ref_ptr<PresetAwareTrackballManipulator> manipulator = new PresetAwareTrackballManipulator;
        const CameraPose overviewPose = desiredCameraPose(OSGB_CAMERA_OVERVIEW, 0.0, nullptr);
        manipulator->setHomePosition(overviewPose.eye, overviewPose.center, overviewPose.up);
        manipulator->home(0.0);
        manipulator->presetFlag = &b->cameraPreset;
        b->viewer->setCameraManipulator(manipulator.get());

        osg::ref_ptr<osg::Camera> camera = b->viewer->getCamera();
        camera->setGraphicsContext(b->gc.get());
        camera->setViewport(new osg::Viewport(0, 0, width, height));
        camera->setProjectionMatrixAsPerspective(
            45.0, static_cast<double>(width) / static_cast<double>(height), 0.5, 1000.0);
        camera->setClearColor(osg::Vec4(0.0f, 0.0f, 0.0f, 1.0f));

        b->root = createSolarSystem(b->statusText, b->hudCamera, &b->fleet, b->aircraftGroup,
                                    &b->clock, width, height);
        b->viewer->setSceneData(b->root.get());

        // 默认第一架飞机（编号 1，赤道单航路点，对应原单机默认状态）；模型缺失时记录资源错误，场景其余部分照常显示
        {
            const OsgBridgeAircraftConfig initial = defaultAircraftConfig(1);
            std::string error;
            addAircraftInternal(b, initial, 0, error);
        }

        b->lastFrame = std::chrono::steady_clock::now();

        // 立即渲染首帧，让 GL 上下文与画面就绪
        b->viewer->frame();
        return b;
    }

    void __cdecl osgb_resize(void* handle, int width, int height)
    {
        Bridge* b = static_cast<Bridge*>(handle);
        if (!b || width <= 0 || height <= 0)
        {
            return;
        }
        // 改变子窗口大小（触发 OSG 的 WM_SIZE 处理），再显式同步相机视口与投影
        if (osgViewer::GraphicsWindow* gw = dynamic_cast<osgViewer::GraphicsWindow*>(b->gc.get()))
        {
            gw->setWindowRectangle(0, 0, width, height);
        }
        applyViewport(b, width, height);
    }

    void __cdecl osgb_frame(void* handle)
    {
        Bridge* b = static_cast<Bridge*>(handle);
        if (!b || !b->viewer.valid())
        {
            return;
        }
        const auto now = std::chrono::steady_clock::now();
        double dt = std::chrono::duration<double>(now - b->lastFrame).count();
        b->lastFrame = now;
        if (dt < 0.0) dt = 0.0;
        if (dt > 0.25) dt = 0.25;
        if (b->state == OSGB_STATE_RUNNING)
        {
            b->clock.simTime += dt * b->timeScale; // 调速：仿真时间按倍率推进（所有飞机共用）
        }
        updateCamera(b, dt); // 视角预设：平滑过渡 + 动态目标跟踪（按真实时间推进，不受暂停影响）
        b->viewer->frame();
    }

    int __cdecl osgb_set_camera_preset(void* handle, int preset)
    {
        Bridge* b = static_cast<Bridge*>(handle);
        if (!b || !b->viewer.valid() || !b->viewer->getCameraManipulator())
        {
            return 0;
        }
        if (preset < OSGB_CAMERA_OVERVIEW || preset > OSGB_CAMERA_FOLLOW_AIRCRAFT)
        {
            return 0;
        }
        if (preset == OSGB_CAMERA_FOLLOW_AIRCRAFT && !selectedFlightOf(b))
        {
            return 0; // 没有可用飞机（模型未加载或飞机数量为 0），无法跟随
        }

        // 记录切换瞬间的实际相机位姿作为平滑过渡起点
        osgGA::OrbitManipulator* manipulator =
            dynamic_cast<osgGA::OrbitManipulator*>(b->viewer->getCameraManipulator());
        if (!manipulator)
        {
            return 0;
        }
        osg::Vec3d eye, center, up;
        manipulator->getTransformation(eye, center, up);
        b->camStartEye = eye;
        b->camStartCenter = center;
        b->camStartUp = up;
        b->cameraPreset = preset;
        b->cameraReference = OSGB_CAMERA_REF_AUTO;
        b->cameraTransitionElapsed = 0.0;
        return 1;
    }

    int __cdecl osgb_get_camera_preset(void* handle)
    {
        Bridge* b = static_cast<Bridge*>(handle);
        return b ? b->cameraPreset : OSGB_CAMERA_FREE;
    }

    int __cdecl osgb_get_camera_reference(void* handle)
    {
        Bridge* b = static_cast<Bridge*>(handle);
        return (b && b->cameraPreset == OSGB_CAMERA_CUSTOM) ? b->cameraReference : OSGB_CAMERA_REF_AUTO;
    }

    int __cdecl osgb_set_camera_orbit_ref(void* handle, int target, int track, int reference,
                                          double distance, double azimuthDeg, double elevationDeg,
                                          char* errorBuf, int errorBufSize)
    {
        clearErrorText(errorBuf, errorBufSize);
        auto fail = [&](const std::string& message) -> int {
            copyErrorText(errorBuf, errorBufSize, message);
            return 0;
        };

        Bridge* b = static_cast<Bridge*>(handle);
        if (!b || !b->viewer.valid() || !b->viewer->getCameraManipulator())
        {
            return fail("三维场景尚未就绪，无法设置相机。");
        }
        if (target < OSGB_CAMERA_TARGET_SUN || target > OSGB_CAMERA_TARGET_AIRCRAFT)
        {
            return fail("相机目标无效：可选 0=太阳、1=地球、2=月球、3=当前选中飞机。");
        }
        if (track != 0 && track != 1)
        {
            return fail("跟踪选项 track 必须为 0（固定机位）或 1（跟随目标）。");
        }
        if (reference < OSGB_CAMERA_REF_AUTO || reference > OSGB_CAMERA_REF_MOON)
        {
            return fail("方位参考无效：可选 0=自动（原默认基准）、1=太阳、2=地球、3=月球。");
        }
        if (reference != OSGB_CAMERA_REF_AUTO)
        {
            const int sameTarget = (target == OSGB_CAMERA_TARGET_SUN && reference == OSGB_CAMERA_REF_SUN) ||
                                   (target == OSGB_CAMERA_TARGET_EARTH && reference == OSGB_CAMERA_REF_EARTH) ||
                                   (target == OSGB_CAMERA_TARGET_MOON && reference == OSGB_CAMERA_REF_MOON);
            if (sameTarget)
            {
                return fail("参考天体不能与观察目标相同：请选择另一个天体作为视线锁定基准。");
            }
            if (target == OSGB_CAMERA_TARGET_AIRCRAFT && reference == OSGB_CAMERA_REF_EARTH)
            {
                return fail("当前选中飞机到地球的方向与当地垂线重合，无法作为视线锁定基准；"
                            "飞机目标可改用太阳或月球作为参考。");
            }
        }
        if (!std::isfinite(distance) || !std::isfinite(azimuthDeg) || !std::isfinite(elevationDeg))
        {
            return fail("相机参数必须是有限数值。");
        }
        if (distance < OSGB_CAMERA_DISTANCE_MIN || distance > OSGB_CAMERA_DISTANCE_MAX)
        {
            std::ostringstream oss;
            oss << std::fixed << std::setprecision(2)
                << "相机距离 " << distance << " 超出有效范围 "
                << OSGB_CAMERA_DISTANCE_MIN << " ~ " << OSGB_CAMERA_DISTANCE_MAX << " 场景单位。";
            return fail(oss.str());
        }
        if (azimuthDeg < OSGB_CAMERA_AZIMUTH_MIN || azimuthDeg > OSGB_CAMERA_AZIMUTH_MAX)
        {
            std::ostringstream oss;
            oss << std::fixed << std::setprecision(2)
                << "方位角 " << azimuthDeg << " 超出有效范围 -180 ~ 180 度。";
            return fail(oss.str());
        }
        if (elevationDeg < OSGB_CAMERA_ELEVATION_MIN || elevationDeg > OSGB_CAMERA_ELEVATION_MAX)
        {
            std::ostringstream oss;
            oss << std::fixed << std::setprecision(2)
                << "俯仰角 " << elevationDeg << " 超出有效范围 -89 ~ 89 度。";
            return fail(oss.str());
        }

        osg::Vec3d pos, up, baseDir;
        double radius = 0.0;
        const DynamicFlight* flight = selectedFlightOf(b);
        if (!orbitTargetState(target, reference, b->clock.simTime, flight, pos, up, baseDir, radius))
        {
            if (target == OSGB_CAMERA_TARGET_AIRCRAFT)
            {
                if (!flight)
                {
                    return fail("当前没有可用的飞机，无法把相机对准飞机。");
                }
                if (reference != OSGB_CAMERA_REF_AUTO)
                {
                    return fail("目标到参考天体的方向与相机上方向重合，无法建立视线锁定基准。");
                }
            }
            return fail("相机目标当前不可用。");
        }
        const double minDistance = radius + OSGB_CAMERA_MIN_CLEARANCE;
        if (distance < minDistance)
        {
            std::ostringstream oss;
            oss << std::fixed << std::setprecision(2)
                << "相机距离 " << distance << " 过小：目标半径约 " << radius
                << "，至少需要 " << minDistance << " 场景单位，避免镜头进入目标内部。";
            return fail(oss.str());
        }

        osgGA::OrbitManipulator* manipulator =
            dynamic_cast<osgGA::OrbitManipulator*>(b->viewer->getCameraManipulator());
        if (!manipulator)
        {
            return fail("当前相机不支持轨道控制，无法设置自定义视角。");
        }

        // 记录切换瞬间的实际相机位姿作为平滑过渡起点
        osg::Vec3d eye, center, camUp;
        manipulator->getTransformation(eye, center, camUp);
        b->camStartEye = eye;
        b->camStartCenter = center;
        b->camStartUp = camUp;

        bool poseOk = false;
        const CameraPose pose = orbitCameraPose(target, reference, b->clock.simTime, flight,
                                                distance, azimuthDeg, elevationDeg, &poseOk);
        if (!poseOk)
        {
            return fail("无法计算自定义相机的目标位姿。");
        }

        b->cameraTarget = target;
        b->cameraTrack = track;
        b->cameraReference = reference;
        b->cameraDistance = distance;
        b->cameraAzimuthDeg = azimuthDeg;
        b->cameraElevationDeg = elevationDeg;
        // 固定机位 / 目标不可用时使用的冻结位姿
        b->customFrozenEye = pose.eye;
        b->customFrozenCenter = pose.center;
        b->customFrozenUp = pose.up;

        b->cameraPreset = OSGB_CAMERA_CUSTOM;
        b->cameraTransitionElapsed = 0.0;
        return 1;
    }

    int __cdecl osgb_set_camera_orbit(void* handle, int target, int track,
                                      double distance, double azimuthDeg, double elevationDeg,
                                      char* errorBuf, int errorBufSize)
    {
        // 兼容旧接口：方位参考为 AUTO（保持原基准方向语义）
        return osgb_set_camera_orbit_ref(handle, target, track, OSGB_CAMERA_REF_AUTO,
                                         distance, azimuthDeg, elevationDeg, errorBuf, errorBufSize);
    }

    void __cdecl osgb_set_time_scale(void* handle, double scale)
    {
        Bridge* b = static_cast<Bridge*>(handle);
        if (!b || !std::isfinite(scale))
        {
            return;
        }
        if (scale < OSGB_TIME_SCALE_MIN)
        {
            scale = OSGB_TIME_SCALE_MIN;
        }
        if (scale > OSGB_TIME_SCALE_MAX)
        {
            scale = OSGB_TIME_SCALE_MAX;
        }
        b->timeScale = scale;
    }

    double __cdecl osgb_get_time_scale(void* handle)
    {
        Bridge* b = static_cast<Bridge*>(handle);
        return b ? b->timeScale : 1.0;
    }

    int __cdecl osgb_play(void* handle)
    {
        Bridge* b = static_cast<Bridge*>(handle);
        if (!b || b->state == OSGB_STATE_RUNNING)
        {
            return 0;
        }
        b->state = OSGB_STATE_RUNNING;
        return 1;
    }

    int __cdecl osgb_pause(void* handle)
    {
        Bridge* b = static_cast<Bridge*>(handle);
        if (!b || b->state != OSGB_STATE_RUNNING)
        {
            return 0;
        }
        b->state = OSGB_STATE_PAUSED;
        return 1;
    }

    int __cdecl osgb_resume(void* handle)
    {
        Bridge* b = static_cast<Bridge*>(handle);
        if (!b || b->state != OSGB_STATE_PAUSED)
        {
            return 0;
        }
        b->state = OSGB_STATE_RUNNING;
        return 1;
    }

    void __cdecl osgb_reset(void* handle)
    {
        Bridge* b = static_cast<Bridge*>(handle);
        if (!b)
        {
            return;
        }
        b->clock.simTime = 0.0;
        b->state = OSGB_STATE_IDLE;
        // 所有飞机统一复位：清除各自的进度偏移，回到各自航线起点（第一个航路点）
        for (std::map<int, osg::ref_ptr<DynamicFlight> >::iterator it = b->fleet.flights.begin();
             it != b->fleet.flights.end(); ++it)
        {
            it->second->resetPhase();
        }

        // 复位同时把视角恢复到初始「日地月整体」预设（立即到位，不走过渡动画）
        b->cameraPreset = OSGB_CAMERA_OVERVIEW;
        b->cameraTransitionElapsed = b->cameraTransitionDuration;
        if (osgGA::OrbitManipulator* manipulator =
                b->viewer.valid() ? dynamic_cast<osgGA::OrbitManipulator*>(b->viewer->getCameraManipulator()) : nullptr)
        {
            const CameraPose homePose = desiredCameraPose(OSGB_CAMERA_OVERVIEW, 0.0, nullptr);
            manipulator->setTransformation(homePose.eye, homePose.center, homePose.up);
        }
    }

    // ---------- 多架飞机管理 ----------

    int __cdecl osgb_get_aircraft_count(void* handle)
    {
        Bridge* b = static_cast<Bridge*>(handle);
        return b ? static_cast<int>(b->fleet.flights.size()) : 0;
    }

    int __cdecl osgb_get_aircraft_ids(void* handle, int* ids, int maxIds)
    {
        Bridge* b = static_cast<Bridge*>(handle);
        if (!b || !ids || maxIds <= 0)
        {
            return 0;
        }
        int written = 0;
        for (std::map<int, osg::ref_ptr<DynamicFlight> >::const_iterator it = b->fleet.flights.begin();
             it != b->fleet.flights.end() && written < maxIds; ++it)
        {
            ids[written++] = it->first;
        }
        return written;
    }

    int __cdecl osgb_add_aircraft(void* handle, char* errorBuf, int errorBufSize)
    {
        clearErrorText(errorBuf, errorBufSize);
        Bridge* b = static_cast<Bridge*>(handle);
        if (!b)
        {
            copyErrorText(errorBuf, errorBufSize, "三维场景尚未就绪，无法添加飞机");
            return 0;
        }
        if (static_cast<int>(b->fleet.flights.size()) >= OSGB_MAX_AIRCRAFT)
        {
            std::ostringstream oss;
            oss << "飞机数量已达上限（" << OSGB_MAX_AIRCRAFT << " 架），无法继续添加";
            copyErrorText(errorBuf, errorBufSize, oss.str());
            return 0;
        }

        // 新飞机默认配置按即将分配的编号（未占用的最小编号）错开起始经度；添加成功后自动选中它
        const int nextId = allocateAircraftId(b->fleet);
        if (nextId <= 0)
        {
            std::ostringstream oss;
            oss << "飞机数量已达上限（" << OSGB_MAX_AIRCRAFT << " 架），无法继续添加";
            copyErrorText(errorBuf, errorBufSize, oss.str());
            return 0;
        }
        const OsgBridgeAircraftConfig cfg = defaultAircraftConfig(nextId);
        int newId = 0;
        std::string error;
        if (!addAircraftInternal(b, cfg, &newId, error))
        {
            copyErrorText(errorBuf, errorBufSize, error);
            return 0;
        }
        b->fleet.selectedId = newId;
        if (b->fleet.flights.count(newId))
        {
            b->fleet.flights[newId]->invalidateStatusText();
        }
        return newId;
    }

    int __cdecl osgb_remove_aircraft(void* handle, int id, char* errorBuf, int errorBufSize)
    {
        clearErrorText(errorBuf, errorBufSize);
        Bridge* b = static_cast<Bridge*>(handle);
        if (!b)
        {
            copyErrorText(errorBuf, errorBufSize, "三维场景尚未就绪，无法删除飞机");
            return 1;
        }
        std::map<int, osg::ref_ptr<DynamicFlight> >::iterator it = b->fleet.flights.find(id);
        if (it == b->fleet.flights.end())
        {
            std::ostringstream oss;
            oss << "未找到编号为 #" << id << " 的飞机，无法删除";
            copyErrorText(errorBuf, errorBufSize, oss.str());
            return 1;
        }

        it->second->detach(b->aircraftGroup.get());
        b->fleet.flights.erase(it);
        if (b->fleet.flights.empty())
        {
            // 删空：没有选中飞机；清空 HUD 状态文字，并让仍在「飞机跟随」的相机回到「日地月整体」预设
            b->fleet.selectedId = 0;
            if (b->statusText.valid())
            {
                b->statusText->setText(NO_AIRCRAFT_HUD_TEXT);
            }
            if (b->cameraPreset == OSGB_CAMERA_FOLLOW_AIRCRAFT)
            {
                osgb_set_camera_preset(b, OSGB_CAMERA_OVERVIEW);
            }
        }
        else if (b->fleet.selectedId == id)
        {
            // 删除的是当前选中对象：自动改选剩余飞机中编号最小的一架
            b->fleet.selectedId = b->fleet.flights.begin()->first;
            b->fleet.flights.begin()->second->invalidateStatusText();
        }
        return 0;
    }

    int __cdecl osgb_set_selected_aircraft(void* handle, int id)
    {
        Bridge* b = static_cast<Bridge*>(handle);
        if (!b)
        {
            return 0;
        }
        std::map<int, osg::ref_ptr<DynamicFlight> >::iterator it = b->fleet.flights.find(id);
        if (it == b->fleet.flights.end())
        {
            return 0;
        }
        b->fleet.selectedId = id;
        it->second->invalidateStatusText(); // 选中切换后 HUD 立即显示新对象
        return 1;
    }

    int __cdecl osgb_get_selected_aircraft(void* handle)
    {
        Bridge* b = static_cast<Bridge*>(handle);
        return b ? b->fleet.selectedId : 0;
    }

    int __cdecl osgb_get_aircraft_status(void* handle, int id, OsgBridgeAircraftStatus* out)
    {
        if (!out)
        {
            return 0;
        }
        Bridge* b = static_cast<Bridge*>(handle);
        if (!b)
        {
            return 0;
        }
        std::map<int, osg::ref_ptr<DynamicFlight> >::const_iterator it = b->fleet.flights.find(id);
        if (it == b->fleet.flights.end())
        {
            return 0;
        }
        it->second->fillStatus(b->clock.simTime, out);
        return 1;
    }

    int __cdecl osgb_update_aircraft(void* handle, int id, const OsgBridgeAircraftConfig* config,
                                     char* errorBuf, int errorBufSize)
    {
        clearErrorText(errorBuf, errorBufSize);
        Bridge* b = static_cast<Bridge*>(handle);
        if (!b)
        {
            copyErrorText(errorBuf, errorBufSize, "三维场景尚未就绪，参数未应用");
            return 1;
        }
        if (!config)
        {
            copyErrorText(errorBuf, errorBufSize, "参数为空，无法应用");
            return 1;
        }
        std::map<int, osg::ref_ptr<DynamicFlight> >::iterator it = b->fleet.flights.find(id);
        if (it == b->fleet.flights.end())
        {
            std::ostringstream oss;
            oss << "未找到编号为 #" << id << " 的飞机，参数未应用";
            copyErrorText(errorBuf, errorBufSize, oss.str());
            return 2;
        }
        std::string error;
        if (!validateAircraftConfig(*config, error))
        {
            copyErrorText(errorBuf, errorBufSize, error);
            return 3;
        }
        it->second->setConfig(*config, b->clock.simTime);
        return 0;
    }

    int __cdecl osgb_reset_aircraft_default(void* handle, int id, char* errorBuf, int errorBufSize)
    {
        clearErrorText(errorBuf, errorBufSize);
        Bridge* b = static_cast<Bridge*>(handle);
        if (!b)
        {
            copyErrorText(errorBuf, errorBufSize, "三维场景尚未就绪，无法恢复默认参数");
            return 1;
        }
        std::map<int, osg::ref_ptr<DynamicFlight> >::iterator it = b->fleet.flights.find(id);
        if (it == b->fleet.flights.end())
        {
            std::ostringstream oss;
            oss << "未找到编号为 #" << id << " 的飞机，无法恢复默认参数";
            copyErrorText(errorBuf, errorBufSize, oss.str());
            return 2;
        }
        it->second->setConfig(defaultAircraftConfig(id), b->clock.simTime);
        return 0;
    }

    int __cdecl osgb_set_trail_visible(void* handle, int id, int visible)
    {
        Bridge* b = static_cast<Bridge*>(handle);
        if (!b)
        {
            return 0;
        }
        std::map<int, osg::ref_ptr<DynamicFlight> >::iterator it = b->fleet.flights.find(id);
        if (it == b->fleet.flights.end())
        {
            return 0;
        }
        it->second->setTrailVisible(visible != 0);
        return 1;
    }

    void __cdecl osgb_get_info(void* handle, OsgBridgeInfo* out)
    {
        if (!out)
        {
            return;
        }
        std::memset(out, 0, sizeof(*out));
        Bridge* b = static_cast<Bridge*>(handle);
        if (!b)
        {
            return;
        }
        out->state = b->state;
        out->simTime = b->clock.simTime;
        out->timeScale = b->timeScale;
        out->cameraPreset = b->cameraPreset;
        if (b->cameraPreset == OSGB_CAMERA_CUSTOM)
        {
            out->cameraTarget = b->cameraTarget;
            out->cameraTrack = b->cameraTrack;
            out->cameraDistance = b->cameraDistance;
            out->cameraAzimuthDeg = b->cameraAzimuthDeg;
            out->cameraElevationDeg = b->cameraElevationDeg;
        }
        out->aircraftCount = static_cast<int>(b->fleet.flights.size());
        out->selectedAircraftId = b->fleet.selectedId;
        out->wingSpan = FLIGHT_AIRCRAFT_SPAN;
        out->trailSegments = TRAIL_SEGMENTS;
        out->aircraftModelLoaded = g_aircraftModelAvailable ? 1 : 0;
        if (!g_resourceErrors.empty())
        {
            std::snprintf(out->resourceError, sizeof(out->resourceError), "%s", g_resourceErrors.c_str());
        }
    }

    int __cdecl osgb_get_body_info(void* handle, int body, OsgBridgeBodyInfo* out)
    {
        if (!out)
        {
            return 0;
        }
        std::memset(out, 0, sizeof(*out));
        Bridge* b = static_cast<Bridge*>(handle);
        if (!b || body < OSGB_BODY_SUN || body > OSGB_BODY_MOON)
        {
            return 0;
        }

        const double simTime = b->clock.simTime;
        out->body = body;
        switch (body)
        {
        case OSGB_BODY_SUN:
            out->radius = static_cast<double>(SUN_RADIUS);
            out->orbitRadius = 0.0;            // 位于世界原点，无公转轨道
            out->revolutionPeriod = 0.0;       // 不适用
            out->rotationPeriod = 0.0;         // 演示中太阳不旋转
            out->axialTiltDeg = 0.0;           // 未设置
            out->orbitPhaseDeg = 0.0;          // 不适用
            out->worldX = 0.0;
            out->worldY = 0.0;
            out->worldZ = 0.0;
            break;
        case OSGB_BODY_EARTH:
        {
            const osg::Vec3d pos = osg::Vec3d(0.0, 0.0, 0.0) * earthWorldMatrixAt(simTime);
            out->radius = static_cast<double>(EARTH_RADIUS);
            out->orbitRadius = static_cast<double>(EARTH_ORBIT_RADIUS);
            out->revolutionPeriod = EARTH_REVOLUTION_SECONDS;
            out->rotationPeriod = EARTH_ROTATION_SECONDS;
            out->axialTiltDeg = EARTH_AXIAL_TILT_DEG;
            out->orbitPhaseDeg = std::fmod(simTime * 360.0 / EARTH_REVOLUTION_SECONDS, 360.0);
            out->worldX = pos.x();
            out->worldY = pos.y();
            out->worldZ = pos.z();
            break;
        }
        case OSGB_BODY_MOON:
        default:
        {
            const osg::Vec3d pos = moonWorldPositionAt(simTime);
            out->radius = static_cast<double>(MOON_RADIUS);
            out->orbitRadius = static_cast<double>(MOON_ORBIT_RADIUS);
            out->revolutionPeriod = MOON_REVOLUTION_SECONDS;
            // 月球随 moonOrbit 绕地球转动、始终以同一面朝向地球（潮汐锁定），
            // 等效自转周期与公转周期相同
            out->rotationPeriod = MOON_REVOLUTION_SECONDS;
            out->axialTiltDeg = 0.0;           // 演示中未倾斜
            out->orbitPhaseDeg = std::fmod(simTime * 360.0 / MOON_REVOLUTION_SECONDS, 360.0);
            out->worldX = pos.x();
            out->worldY = pos.y();
            out->worldZ = pos.z();
            break;
        }
        }
        out->distanceToSun = std::sqrt(out->worldX * out->worldX + out->worldY * out->worldY +
                                       out->worldZ * out->worldZ);
        return 1;
    }

    void __cdecl osgb_destroy(void* handle)
    {
        Bridge* b = static_cast<Bridge*>(handle);
        if (!b)
        {
            return;
        }
        b->fleet.flights.clear();
        if (b->gc.valid())
        {
            b->gc->close();
            b->gc = nullptr;
        }
        if (b->childHwnd)
        {
            ::DestroyWindow(b->childHwnd);
            b->childHwnd = nullptr;
        }
        delete b;
    }
}
