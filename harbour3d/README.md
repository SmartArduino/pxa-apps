# Harbour3D

面向 PXA 软件光栅器的 C++ 游戏引擎。运行时通过头文件接入，不需要单独安装服务。《三号码头》使用这里的投影、骨骼、运动学、视口、光照、天空、建筑、纹理过滤和静态面缓存。引擎目录还提供独立的主机示例与 Blender 离线工具。

## 接入 PXA 应用

将应用与本目录并排放在应用工作区。在应用的 CMake 工程调用 `pxa_add_app` 后加入下面两行，按实际情况替换目标名。

```cmake
add_subdirectory(../harbour3d harbour3d)
target_link_libraries(pxa_main PRIVATE Harbour3D::engine)
```

应用负责创建 PXA Renderer、上传纹理和调色板、接收输入、提交每帧命令。引擎的渲染接口使用 SDK 的 C++ 工具链。仅依赖运动学、碰撞和建筑边界的逻辑测试可使用 C++17。

```cpp
#include <harbour3d/harbour3d.hpp>

void paint(pxa::game::Frame &frame, int width, int height) {
    harbour3d::Camera camera({0, 1.6f, -4}, 0, .09f);
    harbour3d::Scene scene(frame, width, height, 1.05f, camera);
    frame.clear({0x528f});
    const harbour3d::P face[] = {{-1,0,0},{1,0,0},{1,2,0},{-1,2,0}};
    scene.solid(face, 0xe6b2);
}
```

### 环绕相机和动态网格

`orbitCamera(target, radius, yaw, pitch)` 使用弧度，世界 Y 轴朝上，正俯角让相机升高。将触点换算到绘制区域，减去视口中心，再除以 `Scene::focal`，传给 `pickRay(camera, x, y)`。返回值的 `at(radius)` 位于穿过目标的屏幕平行面。用 `ground(near, far, height)` 选择地形时，起点应在表面上方，终点在下方，区间内应只有一次相交。未命中时返回空值。

`MeshPass{scene, texture, depth}` 可用于动态水面、地形和模型。通过 `vertex` 传入世界坐标、纹理像素坐标和调色板光照行。用 `grid<列数>(行数, sample)` 生成共享顶点的双面网格，栈上只保留两行。单独调用 `face` 默认剔除反面，正面在屏幕坐标下为顺时针。启用深度测试需要 `depth16` 暂存区，关闭后由调用方负责从远到近排序。透明高光和 HUD 应单独安排绘制顺序。把 `screenUV` 设为真可在裁剪后用屏幕坐标采样覆盖图案，适合 RGB565 的逐像素有序抖动。

无深度缓冲的场景可用 `OpaqueRect::inside(scene, scene.camera, lo, hi)` 求三维盒子投影的内接矩形。只有当穿过该盒子的每条视线都保证在本帧被不透明材质覆盖时，才能用 `rect.clearOutside(scene, color)` 清除外围。模型的外包围盒、透明面和带孔的网格都不满足这个条件。用不同初始底色渲染同一帧检查漏画，并在目标设备比较硬件整屏填充和局部清屏的成本。

`OrbitGesture::update` 追踪两根手指，单指返回增量，双指返回间距变化比率。将坐标和拖动阈值换算到同一个视口。手势结束时只在 `tap` 为真时执行点击。切后台或重建视口时调用 `reset()`。

`FramePacing` 可在合成速度跟不上提交时减少无效绘制。每隔约 60 帧把累计遥测传给 `observe`。仅当 `active()` 为真时，才在构建下一帧前读取实时遥测并调用 `ready(telemetry, tick.timestamp_us)`。返回假只跳过这次绘制，仿真和输入继续处理。触控时调用 `interact()`，重建渲染器时重置状态。读取遥测失败时正常绘制。

### RGB565 渐变和水面特效

`Gradient565<起始索引, 段数, 边长>` 使用 64×256 的光照调色板。每段预留连续 4 个索引（2×2）或 16 个索引（4×4），从 1 开始避开透明色。材质打包时将这些索引从普通纹理的量化范围中剔除。每段的 `tile<段号>()` 只需上传一次，选择相应的纹理槽并打开 `MeshPass::screenUV`。亮度变化时调用 `bake` 写入调色板，再统一上传。每段顶点光照用 0 到 63，端点和下一段的起点颜色相同。暗部大面积缓变可用 4×4，强对比的窄渐变通常用 2×2 即可。

```cpp
using Sky = harbour3d::Gradient565<248, 2>;
constexpr auto low = Sky::tile<0>(), high = Sky::tile<1>();
bool ready = Sky::bake(palette, [](float t) {
    return Sky::RGB{8 + 32*t, 16 + 128*t, 27 + 153*t};
});
```

大面积不透明渐变可用固定光照行加速。在前 64 行之后为每段多预留一行（512 字节）。先调用 `bake`，再选择下面的方式生成索引纹理，最后上传包含附加行的完整调色板。

- 2×2 使用 `packRows(palette, firstRow)` 和 4×64 的 `stripTile()`。各段可共用同一张索引纹理，只需在初始化时上传一次。
- 4×4 单段使用 `compactRow(palette, row, strip)`。每个亮度下的 16 个阈值最多对应 4 种 RGB565 颜色。光照变化时同步更新 16×64 的索引纹理和调色板，保留每种颜色的覆盖比例。

将 `MeshPass::gradientRow` 设为对应的附加行号，顶点亮度仍为 0 到 63。引擎在裁剪后沿屏幕对角线排列阈值，以纹理 V 坐标插值亮度。索引 0 也会被采样，须关闭透明索引。需要严格的二维 Bayer 排列时使用上面的 `screenUV` 路径。

`PlaneCoverage::bake(dest, limit, camera, w, h, focal, center, radius, sample)` 把水平面局部特效投影为 A8 蒙版。传入场景相机、渲染尺寸和 `Scene::focal`。回调 `sample(dx, dz)` 接收相对中心的世界坐标，需自行在圆周和容器边界外返回 0。输出紧密排列，最多占用 `limit × limit` 字节，单边上限为 256。返回的 `Sprite` 保存实际采样尺寸和屏幕位置，宽为零时跳过绘制。上传对应尺寸的蒙版后，开启 `solid_color` 和 `texel_alpha` 绘制。若支持区域更新，可在首次上传后复用纹理。只在特效有效期内更新，贴近水平视线或覆盖范围跨过近裁剪面时可跳过。

## 主机示例和测试

从本目录运行。依赖仓库内的 PXA SDK、支持 C++26 的编译器、CMake 和 Python 3。其他目录布局可用 `-DPXA_ROOT` 指向 SDK 根目录。主机示例使用 SDK 的真实命令校验和光栅化路径，把最后一帧写成 PPM。桌面 Transport 适配器只在示例内编译。

```sh
out="../../../local/artifacts/harbour3d/$(date +%Y%m%d-%H%M%S)"
cmake -S . -B "$out/build" -DCMAKE_BUILD_TYPE=Release
cmake --build "$out/build" --parallel
ctest --test-dir "$out/build" --output-on-failure
"$out/build/harbour_demo" "$out/beacon.ppm"
```

## 运行时约定

| 模块 | 接入方式 |
|---|---|
| 视口与相机 | `Viewport::fit` 根据分辨率、圆屏和安全区计算渲染尺寸与 160×120 的 HUD 坐标。质量参数 1、2、3 分别为流畅、清晰和原生。仅在返回值的 `nativeChoice` 为真时单列原生档。原生档直接采用面板尺寸，使用清晰档的资源和几何预算。创建失败时由调用方降档重试。世界坐标 Y 向上，正 Z 向前，长度用米，角度用弧度。相机空间以向下为正 Y。 |
| 投影和纹理 | `Scene::solid` 和 `Scene::textured` 接收依次环绕的凸三角形或四边形。大批量网格先用 `Projection::screen` 变换共享顶点，再给每个面单独传 UV。屏幕坐标与 UV 为 Q4，深度为 Q8。调用底层接口时，裁剪后统一执行一次 `packDepth`。 |
| 视锥和墙面 | `Frustum<Bounds,200>` 处理每米 200 单位的包围盒。墙面用 `WallProjection` 按相机射线还原纹理坐标。只对非退化的平面四边形启用，裁剪后顶点数最多为 10，细分层数不超过 `levels`。 |
| 静态网格 | `BlockMap<Count, Edge, Half, Intersects>` 在编译时生成 XZ 网格位图。两轴范围均为 `[-Half*Edge, Half*Edge)`。回调 `Intersects(GridCell, id)` 必须包含所有可能相交的对象，预留视距或碰撞半径。`query(x,z)` 的游标用 `next()` 按编号降序遍历，到末尾返回 -1。越界或第三个参数为 true 时遍历全部对象。 |
| 可见性 | `Visibility<Edge, Half, Objects>::reject(x,y,z)` 返回该相机格的剔除位图，传给 `BlockMap::query(x,z,false,mask)`。坐标越界或高度超出烘焙范围时返回空指针。离线工具 `harbour.visibility` 仅合并共面且完全相接的矩形。遮挡判定要求从整个相机格到目标包围盒的视线都经过同一面不透明墙，开口不能算入墙面。 |
| 光照贴图 | `lightmap` 在每个输出纹素中心双线性采样亮度，128 表示原亮度。索引 0 保留透明，其他索引保留高四位色相，低四位明度限制在 1 到 15。每级缩小图使用同一张连续光照图，根据该级的单元宽度和留边设置 `repeat`、`inset`。 |
| 门洞 | `DoorPortal` 接收相机、外法线的 X 分量（±1）、墙面 X、开口的 Z 下限和上限、门槛和门楣高度。仅适用于 X 固定的墙面。将凸面各顶点的 `outside(x,y,z)` 结果按位与，非零才能剔除。相机在室内或面跨过墙面时保留。 |
| 采样 | `AreaFilter<hue>` 为 16 色相、每色 16 灰阶的索引图生成缩小图。正的 island 参数限制在同一贴图格，负值启用周期寻址。相邻格不能共享过滤边缘。 |
| 纹理层级 | `TextureLod<N>::select` 使用裁剪前的相机空间平面、Q4 UV、代表深度和焦距，结合投影面积与主方向梯度，返回 0、1 或 2。每个稳定面编号使用 2 位记录上次的层级。换页时应保留编号，动态面传 -1 跳过历史记录。 |
| 光照探针 | `probeLight(map,x,z,sun)` 接收浮点网格坐标和 0 到 1 的日照强度。每字节高 4 位存遮蔽，低 4 位存灯光。函数解码后双线性插值，返回亮度增量。无法取齐四个邻点时返回 0，地图边缘应留一圈零值。 |
| 动态投影 | `ShadowStamp::line(a,b,r,ink)` 接收相对地面锚点的两个投影坐标、半径（米）和遮蔽强度。把骨架和车架投到同一平面后合并，交叉处取最大强度。`bake` 写入 48×64 字节并返回相对锚点的地面矩形。调用方须检查 `overflow`，在接收面上做深度测试，只在形状改变时更新纹理，重新绑定时清空缓存。 |
| 圆形控件 | `Dial::bake(d,pixel)` 按控件实际渲染直径生成对称采样坐标。用 `alpha` 与 `ring` 生成 8 位覆盖率，按 `texel_alpha` 绘制。切换分辨率或安全边距后按新直径重建。 |
| 光照和天空 | `bakePalette` 的输出是 64×256 个 RGB565 值。输入包括 16 个色相、256 组日夜 RGB 对、0 到 16 的日照级和 0 到 3 的降雨级。第 39 行给天空，第 40 至 63 行给雾。可选的 `matte` 参数指向 16 组 RGB8 值。第 1 至 38 行及相应雾色用索引 16、32 至 240（步长 16）存放第 1 至 15 组漫反射色，索引 0 和界面、天空行保持原样。这些颜色需要单独量化，不能经过按普通色相处理的光照贴图过滤器。全景天空以两条 256×64 纹理上下拼接，`drawPanorama` 按相机方向环绕采样。 |
| 预计算与缓存 | `DisplayList` 使用调用方的固定容量空间。视图状态连续两次一致才开始录制，只有 `finish` 后才能回放。带透明镂空的贴图面录制时须设置 `SavedFace::cutout`，回放时索引 0 保持透明。状态键须包含镜头、投影、光源、材质版本。贴图换页或遇到动态表面时调用 `invalidate`。 |
| 建筑与碰撞 | `shopWalls` 根据外框、门洞、墙厚和朝向拆分碰撞盒。相机和人物共用开口。用 `hitsRect` 检测圆与矩形，用 `safeFraction` 对已分段的单次运动求首次碰撞前的安全比例。 |
| 人物 | `Humanoid` 提供 12 个关节分区、步态、落脚、乘车、转身、对话姿势、握持、两段式 IK 和混合。骨骼以 Blender 的 X 向右、Y 向前、Z 向上为准。游戏通过回调提供每只脚的踏面和地面高度。 |
| 车辆 | `Chassis` 接收轴距、后轴偏移、前后半轮距和半径。`integrate` 按后轴弧线移动，`steer` 计算内外轮转角，`rollWheels` 累计独立轮程。`Suspension::fit` 根据地形估算车身俯仰和侧倾。`CarRig` 控制轮子、车门和驾驶舱。 |
| 运动响应 | `Spring::step(goal, dt, omega)` 按秒推进临界阻尼跟随，适用于肩带和衣摆。`Bounce::at(age, start, speed, restitution)` 计算碎片落地反弹一次后的高度和水平运动时间，水平位移等于初始水平速度乘以 `travel`。 |
| 时间 | `Clock` 以微秒接收帧间隔，默认每秒 60 次逻辑更新，每帧最多追赶 6 步。返回值为渲染插值比例。 |

角色和车辆的最小输入结构见 `tests/engine.cpp`。玩法、音频、剧情、地标和美术资产由应用提供。物理模块适合角色与轮式车辆的运动和接触查询，不包含通用刚体约束求解器。

### 曲面光照和轮廓

`Point.normal` 为零时保留面法线，否则取方向表中第 `normal - 1` 项。用 `Poly::index(i)` 读顶点，首个索引的高四位由 `smoothMask()` 读取，分别控制各角是否参与插值。单个网格最多寻址 4096 个点。离线使用 `harbour.normals.SmoothFans`，按相连边、材质组和折角确定平滑范围，避免隔着薄壁混合法线。每根骨骼只需用 `CurvedLight::local` 将光线转到局部空间一次。

`LocalLight::add` 累积附近灯的方向和衰减权重，接触阴影沿反方向偏移。`LightMote::drift` 用秒数、粒子编号和固定种子计算世界空间相对位置及明度。用透明精灵绘制时读取场景深度，保持原深度不变。

在不透明场景绘制完毕、界面绘制之前调用一次 `smoothForeground`。Host 支持 `DEPTH_EDGE_AA` 时，在前景矩形内沿扫描线检测深度突变并混合相邻颜色。旧 Host 会跳过该步骤。纹理页合并或追加缩小层时，透视采样的环绕周期必须和整页实际上传的宽高一致。

### 屏幕采样、车灯和文字

在背面剔除之后调用 `Projection::missesSamples(a,b,c,d)` 可提前排除不覆盖像素中心的微小面。三角形重复传入第三点，跨裁剪面的多边形仍交给 `encode`。使用 `shortPerspectiveSpan` 时传入裁剪后的 Q4 坐标和原始 Q8 深度，之后再调用一次 `packDepth`。这个判断只用于带调色板光照的短跨度不透明面。长墙、路面、负 UV 和透明层保留透视三角形路径。

`LowBeam::intensity(x,t)` 生成左右两束近光的合并亮度。横向参数范围为 −1 到 1，纵向参数从保险杠的 0 增至远端的 1。可在加载时烘焙为索引色小图。`LowBeam::range(limit,clear)` 以 0.6 米步长查询可通行距离。将光斑四角贴合地形，在不透明场景之后用深度测试和透明混合绘制。静止镜头缓存须同时记录车辆位姿、破损程度、日照与光源开关。

`GlyphPair{width,height}` 把逐行连续、每像素 2 位且低位在前的字形展开为一对 A8 蒙版。为每格预留 `pitch() × rows()` 个字节，先清零，再调用 `bake(dst,stride,packed,inkWidth)`。英文字形可按半宽读取，源数据仍按全宽排布。描边源矩形位于本格右侧，从横向偏移 `width` 开始，宽高分别比正文多 2。先将描边绘制到正文位置左上方一个像素，再以目标色绘制正文。字库换页时，应保留当前帧已引用的字形。支持 `region_upload` 的 Host 可以只上传变动格所在的矩形。

### 小图标、指针和面板

用 `tools/harbour/icons.py` 把 SVG 路径转换为 4 位透明度蒙版。输入是 JSON 数组，每组提供 C++ 枚举名 `enum`、数组名 `table`、偶数边长 `side` 及按枚举顺序排列的 `icons`。路径使用 24 × 24 坐标。描边宽度由 `stroke` 设置，填充图形取 0。采样时先放大 8 倍，用覆盖面积还原细线。工具支持 `--check` 校验和 `--preview` 多尺寸预览。

```sh
python3 -B tools/harbour/icons.py ../pier-3/art/hud-icons.json ../pier-3/generated/controls.inc --check
```

用 `IconMask<N>::bake(dst,stride,side)` 在界面尺寸改变时直接烘焙目标像素大小。贴图中每个字节先存低四位，输出为 A8。绘制时启用 `solid_color` 和 `texel_alpha`，使同一枚图标可以换色。小尺寸需单独检查负空间和描边。

`BearingArrow::bake` 接受弧度角、半径和描边像素宽度。输出是并排的轮廓、内芯蒙版，缓冲区需要 `2 * side * side` 字节。方向不变时复用上次上传的区域。同一帧出现的不同指针各占独立格。地图、指针和面板共用纹理页时，采样范围在各自矩形内缩半个纹素。

`NineSlice{side,border}.draw(width,height,emit)` 以目标像素为单位，回调顺序为目标矩形和源矩形的左上角、宽高。四角保留原始尺寸，边沿单轴拉伸，中央使用平色或低频材质。将九块合并为一批精灵。

### 输入与场景预算

WASI 应用在宿主渲染目标和常驻资源就绪后调用一次 `MemoryBudget::acquire()`。它给常规分配器保留 512 KiB 的可复用空间，按总量从大到小尝试增长，返回本模块独占的缓存区。用 `take(字节数)` 划分原始空间，或用 `takeArray<T>(数量)` 自动对齐并构造对象数组。对齐或容量检查失败时原有空间不变。拿到空区间时继续使用原有小缓存。改变画质或方向只需重建宿主资源，避免再次增长。使用这一方式时，应用应允许线性内存移动，不能让宿主跨增长保留指向访客内存的地址。需要固定地址的设备可在分架构清单中设置较小的固定上限。

每次收到按键事件，把新按下的位交给 `PressQueue::push`。松开只更新持续状态。游戏逻辑用 `take(方向键掩码)`，菜单用 `pop()`，切换输入焦点时调用 `clear()`。队列最多保留八次输入。单车使用 `BicycleLean::step` 计算倾角，曲率单位为每米，速度单位为米每秒，步长单位为秒。

每个实体使用独立的 `MeshLod` 保存模型级别。远景衣着、头发和道具保留近景剪影及骨骼轴心。先分配路面和建筑外壳，再用 `DetailBudget::fits(剩余字节,预计字节,回差字节)` 判断一组附属物能否进入绘制列表。被省略的组要等余量回升后才恢复。预留简化网格和界面的空间，并继续逐条检查实际命令长度。自由视角下，剔除和纹理优先级应使用碰撞修正后的镜头位置、俯仰和裁剪后的投影面积。

同一面片的剔除、纹理层级和扫描线选择可共用 `Projection::Footprint`。先检查所有顶点是否落在同一裁剪平面外，再把矩形传给 `missesSamples`。返回真表示没有像素中心落在面片内。返回假且 `right >= 0` 时，原面片在视口内，可直接走 `encodeInside`。其余情况调用 `encode`，输出至少三个顶点后用 `Footprint::clipped` 重算范围。不要把跨近裁剪面的旧边界用在裁剪后的多边形上。

`InstanceLists<List, 每件面数上限>` 按实例隔离静止模型的投影缓存。用 `bind(arena, 实例数)` 一次申请内存。调用 `begin` 时提供稳定的实例序号、网格地址、视图及光照键和骨骼姿态，命中时返回可回放列表。未命中时照常绘制，只有输出指针非空时才录制，完成后调用 `finish()`。车辆正在转向、开门、受损或需要动态图块时应重新判断缓存条件。分配失败或记录溢出时仍可正常逐面绘制。

移动镜头下可以用 `SurfaceCache<Projection::Corner>` 复用原始 UV 和逐角烘焙亮度。用 `bind(arena, 面数)` 申请可选空间。调用 `get(面号, 光照键, 临时角点数组, 填充函数)` 时，面号必须跨分区换页保持唯一，光照键要覆盖所有改变输出的状态。键为零、面号越界或空间不足时，只写入临时数组。水波、局部闪光等动态效果可用零键绕过缓存。不要存入投影坐标、视距选出的纹理层级或随时可能换页的图集槽位。网格或烘焙数据发生变化时，重新绑定或更换键。

对同一组静态顶点先用 `Frustum::visible` 排除视野外的组。当包围盒包含全部顶点且 `contains(box, far - near)` 成立时，整组可用 `Projection::screenInside`。两个测试使用相反方向的安全边距。与裁剪平面相交的组仍要逐点调用 `screen`，动画或变形超出原始包围盒的模型也走逐点路径。

定机位可以调用 `GroupCache<T>::bind(arena,组数,四边形数)`。先用 `FaceBatch` 暂存一组裁剪结果，完整时用 `store` 同时记录图块请求和 `BudgetRange`。每个依赖剩余字节的细分分支都用 `fits(组起点,追加代价,上限)` 记录判断。回放前用 `find(组号,组起点)` 检查，再重放图块优先级并重新执行整组容量检查。镜头、光照、资源绑定或遮挡状态改变时调用 `clear()`。水面等动态面按帧生成。空间不足时可退回单面缓存，带流式请求或动态细分的面应保留实时绘制。

`JointLod<材质,骨骼数>::bake` 从分骨低模提取各段范围和正面 UV。用 `complete()` 校验骨骼覆盖后，向 `pose` 传入原骨骼姿态、模型空间眼点和材质回调。近景和剧情角色继续使用实体网格。

### 车辆与受伤

`VehicleHull::contact` 用前后悬和半车宽构造胶囊体，输出接触点和从本车指向对方的单位法线。将两车的世界速度和该法线交给 `CollisionLoad::measure`，沿法线的接近速度决定冲击，切向速度只产生轻微擦伤。持续接触要按碰撞对象去重。`Vitality` 先扣护甲再扣生命，`step` 按模拟时间更新受伤保护。`BicycleHop` 的 `lift` 和 `tilt` 由骑手与车架共用，地面阴影独立投射。

`Vitality::wounded()` 和 `absorbed()` 分别表示最近一次有效命中扣除了生命和护甲。两者可以同时成立。用 `trail(previousHealth, health)` 和 `trail(previousArmor, armor)` 绘制短暂的损失段。每次模拟步调用一次 `step`。读档或复活时只恢复生命、护甲和所需的保护时间，清空临时反馈。

`PassingLane::aim` 使用行人的单位行进方向、原目标点和障碍位置计算临时绕行点。每人保留一份状态，转身或换路时将 `side` 清零。下一步仍要通过场景碰撞检测。移动交通工具时只写回路线计算得到的位置、朝向和轮转相位，保留车损和起火状态。

`StopLamp::step(是否制动, 秒数)` 随物理步进更新，`emission(车尾损伤)` 返回 0 到 1 的亮度。灯位要与车身共用悬挂和变形，先绘制场景深度再提交带透明边界的灯片。湿路倒影单独贴合路面，并检查灯后是否有路障。

`WheelSpray::step` 接收物理步长、实际移动前后的位置、车头朝向、出水车轴相对车心的纵向偏移、半轮距、雨量和露天检测函数。位移用米，时间用秒，雨量取 0 到 1。倒车时选前轴，腾空和干燥时将雨量设为零，已有水滴会自然落下。绘制时用 `position()` 取得世界坐标，按该处路面高度叠加 `rise()`，只读场景深度。每个实例保留八组水滴，帧内无需分配内存。

## 建筑、烘焙和面片检查

[模型与贴图工具手册](ASSETS.md) 包含可直接生成的 Blender 高低模示例、投射烘焙、带符号曲率、UV 拉伸热图、自动减面和运行时切换。统一入口为 `tools/asset_pipeline.py`。CMake 在找到 Blender 时自动启用 `assets` 集成测试。

将本目录的 `tools` 加入 Python 模块搜索路径后即可导入 `harbour`。普通 Python 可运行矩形切分、面片方向、UV、光照与遮挡测试。创建 Blender 物体、检查封闭壳体及预渲染时使用 Blender 后台进程。

`harbour.unwrap.patches(obj, selected)` 沿共享边生长 UV 岛，保留标有 `strip` 的成对三角形。`pack(charts, width, height)` 为每块分配一个带一像素外扩区的矩形，返回网格、面索引和逐角纹素坐标。建议保留原始材质坐标，把新坐标写入独立 UV 层。对量化后的三角形检查零面积和相交，再用原 UV 采样底色。烘焙可动模型时，按关节分组投射局部遮蔽射线，避免把抬手、开门时会移动的影子固定在底色上。

- `Architecture.bay` 在墙面上切分门洞、招牌和窗孔，保留周围 UV 的比例。传入空材质得到真正的开口。`box` 可替换每一面的材质。`finish` 写入 UV 和逐角光照通道。
- `bake_ground` 在地面顶点进行早晨、正午和下午的遮挡采样，叠加遮篷和夜灯衰减。共边顶点应使用相同的世界坐标。
- `StaticLightField.from_blender(objects, lights)` 从常驻不透明网格创建 BVH。灯源按（X、北向坐标、高度、半径、强度）传入。采样时从 24 个固定方向中选出朝向表面外侧的方向，另行检查灯源遮挡。场景变换更新后，对新建的网格调用一次 `shade_mesh(obj, emissive)`，再导出逐角昼夜光照。重复烘焙会叠加明暗。自发光材质、动画和多时段日照面保留各自的光照。用 `probe(point)` 生成移动物体所需的采样网格。
- `check_face` 在三角形补齐第四个点之前检查顶点与量化 UV。`outward` 检查绕序与法线。`separated` 给出一组分离轴，判断两个共面凸多边形时应交换顺序再查一次。`solid` 在 Blender 中检查连通、封闭、法线、自穿插和毫米量化后的塌面，只对设计为封闭的零件调用。
- `bake_views.py` 用 Blender 后台 Cycles 合并指定模型，按同一比例输出多角度透明 PNG 及 `views.json`。方向、世界宽度和原点 UV 可以用于远景替身或物品预览。该工具不改写源模型。游戏仍可选择使用真实低模。

用同级游戏的接应艇验证预渲染时，在本目录执行下列命令。

```sh
out="../../../local/artifacts/harbour3d/$(date +%Y%m%d-%H%M%S)"
blender -b ../pier-3/art/launchDeck.blend --python-exit-code 1 -P tools/bake_views.py -- \
  --also ../pier-3/art/wheelDeck.blend --views 8 --size 256 --samples 12 --output "$out/launch"
```
