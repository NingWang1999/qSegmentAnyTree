# qSegmentAnyTree · CloudCompare 单木分割与拆分

在 CloudCompare 里点选树干，按水平半径保留整棵树及周围邻木。插件调用 [SegmentAnyTreeV2](https://github.com/SmartForest-no/SegmentAnyTreeV2) 在本机分割，按树号分色，生成可以逐块隐藏、剪切和合并的点云。点选只确定裁剪圆心，目标树由操作者确认。

**[下载 Windows x64 安装包](https://github.com/NingWang1999/qSegmentAnyTree/releases/latest)** · [使用记录与问题反馈](https://github.com/NingWang1999/qSegmentAnyTree/issues)

仓库为私有仓库。请先登录获邀的 GitHub 账号并接受邀请。在 Releases 的 Assets 下下载 **qSegmentAnyTree-v1.0.0-Windows-x64.zip**。GitHub 自动生成的 Source code 压缩包中没有 DLL 和 CUDA 扩展。

## 选一个入口

将 ZIP 完整解压到本机固定目录，例如 `D:\Tools\qSegmentAnyTree`。保留整个解压目录，勿在压缩软件内直接运行。首次使用需联网。无需编译、安装 Visual Studio 或手工复制 DLL。

| 你的任务 | 双击 | 实际操作 |
|---|---|---|
| 只拆分和精修已有树号的点云 | **Review.cmd** | 首次下载官方 CloudCompare 2.14.0 免安装版，检查拆分功能后打开软件。无需 WSL 或 NVIDIA 显卡 |
| 首次进行模型分割 | **Install.cmd** | 准备 CloudCompare、Python 3.10、推理依赖及官方模型，运行 GPU 自检 |
| 已完成模型安装 | **Start.cmd** | 从本目录启动带插件的 CloudCompare |
| 排查故障 | **Check.cmd** | 检查包内文件、DLL、WSL、CUDA 及模型推理，不读取研究点云 |

建议将 Start.cmd 的快捷方式放到桌面。这个启动入口只为当前进程加入插件路径。直接打开旧版 CloudCompare，或双击已关联的 BIN 文件，可能会进入原安装。默认使用官方稳定版，不改动原 CloudCompare、Treeiso 或系统 PATH。

## 完整推理的准备工作

- 推荐 Windows 11 x64、WSL2 Ubuntu 24.04 x86_64，Windows 用户和 Ubuntu 用户均按普通用户运行。初次安装为依赖、模型和缓存预留约 25 GB 可用磁盘空间。模型和依赖下载量为数 GB。
- 使用支持 CUDA 12.1 的 NVIDIA 驱动。本包面向计算能力 8.x 或 9.0 的 GPU，实测为 RTX 4070 12 GB。官方建议推理显存至少 16 GB。12 GB 的可用范围受场景和其他程序影响。本包尚未适配 RTX 50 系列及 CPU 推理。
- 在 PowerShell 执行 `wsl -l -v`。已有 Ubuntu 且 VERSION 为 2 时，直接执行 `wsl -d Ubuntu -- nvidia-smi`，应能看到 GPU。若尚未安装，请按 [微软 WSL 安装说明](https://learn.microsoft.com/zh-cn/windows/wsl/install) 用管理员 PowerShell 执行 `wsl --install -d Ubuntu`，按提示重启，首次打开 Ubuntu 设置用户名和密码。Ubuntu 内需有 python3、curl 和 ca-certificates。
- 若发行版名为 Ubuntu-24.04，在同一个 PowerShell 窗口执行下方命令。每次启动都应使用实际发行版名。无需更改系统默认 WSL。

```powershell
$env:QSAT_DISTRO = 'Ubuntu-24.04'
.\Install.cmd
.\Start.cmd
```

安装成功时会看到 `PASS: CloudCompare` 和 `PASS: GPU model, fusion and point labels.`。首次安装下载的是第三方软件和模型文件。插件处理扫描时通过本机进程管道传递体素和预测标签，不上传研究点云。无需登录外部推理服务。

## 从扫描到单木 PCD

1. 在启动的 CloudCompare 中打开拼接好的点云。选择 DB Tree 里的**单个点云实体**，不要选文件夹。确认 Z 轴向上。保留目标树树冠、周围邻木和部分地面。
2. 选择 **Plugins → SegmentAnyTreeV2 · 单木分割与拆分**。点 **点选树干裁剪** 并在三维视图中点选树干。默认半径 15 米，保留全部高度。半径设为 0 或选择 **整片分割** 可以处理已粗裁的整片点云。
3. 选对原始坐标单位，首次先用每窗口 30 万体素。保留 **按树号分色并拆成独立点云** 的勾选，点 **开始分割**。如只想要带标签的单份点云，取消勾选即可。
4. 完成后展开 **SATv2 分割块**。原始点云被隐藏，可以重新勾选显示。Tree 0001、Tree 0002 等都是独立点云。**0000 未分配** 中可能有地面、孤立枝条和其他未归属的点，建议检查后再取舍。
5. 先另存 BIN 工程。逐块隐藏无关部分，检查相互接触的树冠，从邻木块中找回属于目标树的枝条。合并和精修后选中目标树，按 Ctrl+S 另存为 PCD。以外业树号命名，模型编号只对单次推理有效。

**已有分割结果**时，将带 `PredInstance` 的整份点云交给精修同学。对方用 Review.cmd 打开，选中该点云，运行同一插件并确认直接拆分。已有独立分割块的 BIN 可以直接精修。只有 RGB 或 Treeiso 其他命名的标量场时，不会自动识别为本插件的树号。

| 标量场 | 含义 |
|---|---|
| PredInstance | 正整数为树号，0 为没有分配给任何一棵树 |
| PredSemantic | 0 地面、1 木质、2 叶片。与树号独立 |
| SATv2_TreeScore | 同一棵树各点共享的融合评分，不能据此定位局部错误 |

## 调参和排障

- **抽样窗口数为 0**。10 厘米非空体素按半径 12 米、步长 3 米的重叠窗口推理。30 万是单个窗口的上限。没有触发抽样时，调大上限不会增加进入模型的体素数。
- **出现超限抽样**。显存允许时可以在相同区域尝试 45 万、60 万，比较控制台中未获投票数和实际枝条完整性。发生 CUDA 显存不足时先释放其他程序占用或降低上限。系统内存不足时先缩小裁剪半径。原始点数没有 1 亿点硬门槛，实际容量仍受内存、窗口密度和分割块大小约束。
- **插件没有出现**。确认是由包内入口打开的新窗口。运行 Check.cmd，查看是否通过 DLL 检测。同一台机器有旧 Qt 5 插件时，Qt 6 宿主可能提示旧插件不兼容，请看本次加载和检查结果。
- **下载中断**。恢复网络后重跑 Install.cmd。大文件需要访问 GitHub、PyPI、PyTorch、PyG 和 CloudCompare 官网。若校验失败，请先保留出错文件和提示，核实来源和网络。不要跳过校验。
- **从官方网站手动准备宿主**。若自动下载受限，可从 [CloudCompare 官网](https://www.cloudcompare.org/release/) 获取 2.14.0 Windows x64 7z 免安装包，并解压到独立目录。用下方方法指定目录。
- **运行脚本受到系统策略限制**。请按所在机构的程序审核流程处理。安装包未做商业代码签名，可用 Release 附带的 SHA-256 文件核对 ZIP 完整性。

### 使用已有的 CloudCompare

支持官方 Windows x64 2.14.0 免安装版（Qt 6.8.3）和已验证的 2.14.alpha 2025-09-13（Qt 5.15.2）。其他日期、架构和自编译版本不能保证二进制兼容。入口按宿主文件哈希选择 DLL，未匹配时会停止。默认不设 QSAT_CC 即使用自动准备的稳定版。

```powershell
$env:QSAT_CC = 'D:\Tools\CloudCompare'
.\Review.cmd
```

### 安装位置和升级

Windows 宿主和校验日志位于 `%LOCALAPPDATA%\qSegmentAnyTree`。WSL 运行环境为 `~/qsatv2/releases/v1.0.0`，模型与下载缓存位于 `~/qsatv2/cache-v1`。升级时将新版完整解压到新目录，运行新版安装入口。保留旧目录即可回到原来的发布包。

## 实测与边界

已在两个受支持的 Windows 宿主上使用 [Treeiso 公开松林样例](https://github.com/iLJaXn/treeiso/tree/main/data) 进行命令行 GPU 推理及拆分。1,544,202 个点得到 14 个正树号和一个未分配块。共 35 个窗口，最大窗口 172,818 个非空体素，30 万限制下没有抽样。结果用于验证功能，未评定其他树种和采集条件下的精度。高密度扫描仍须人工检查邻木混入和末端枝条。

开发者可参阅 [构建说明](https://github.com/NingWang1999/qSegmentAnyTree/blob/main/docs/BUILD.md)。插件基于 GPL-2.0-only 发布，第三方组件及来源见 [THIRD_PARTY.md](THIRD_PARTY.md)。研究中请引用 [Wielgosz、Puliti 与 Astrup 的 SegmentAnyTreeV2 论文](https://arxiv.org/abs/2606.08206)。
