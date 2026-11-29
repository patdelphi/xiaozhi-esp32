/*
 * 程序说明：Waveshare ESP32-S3-RLCD-4.2 Las Vegas 老虎机纯 C++ 核心引擎头文件
 * 支持两种拉斯维加斯标准机台：
 *   1. Classic 777（3 轴 × 3 行，中心单线，机械拉杆动画）
 *   2. Vegas 5 线（5 轴 × 3 行，5 条标准赔付线，含 WILD 百搭与 FREE Scatter 免费旋转）
 */

#ifndef SLOT_ENGINE_H_
#define SLOT_ENGINE_H_

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// 老虎机机台类型
enum class SlotMachineType : uint8_t {
    kClassic777 = 0,
    kVegas5Line = 1,
};

// 老虎机符号枚举（共 8 种高对比 1-bit 符号）
enum class SlotSymbol : uint8_t {
    kSeven = 0,
    kDiamond = 1,
    kBell = 2,
    kBar = 3,
    kStar = 4,
    kCherry = 5,
    kWild = 6,
    kFree = 7,
    kCount = 8,
};

// 游戏主状态机
enum class SlotState : uint8_t {
    kIdle = 0,       // 待机等待拉杆
    kLeverPull = 1,  // 777 机械拉杆下压动画
    kSpinning = 2,   // 滚轮旋转与逐列急停
    kWinShow = 3,    // 中奖展示与余额计数递增
};

// 覆盖层界面
enum class SlotOverlay : uint8_t {
    kNone = 0,
    kMenu = 1,
    kPaytable = 2,
    kBankrupt = 3,
};

// 菜单触发的外部切页动作
enum class SlotMenuAction : uint8_t {
    kNone = 0,
    kExitHome = 1,
    kExitCast = 2,
};

// 音效事件（由上层 SlotManager 消费合成 PCM）
enum class SlotSfxEvent : uint8_t {
    kLever = 0,
    kTick = 1,
    kStop = 2,
    kTension = 3,
    kWinSmall = 4,
    kWinBig = 5,
    kFreeTrigger = 6,
    kBankrupt = 7,
    kUiClick = 8,
    kCoinTick = 9,
};

// 单条中奖线路明细
struct SlotLineWin {
    int line_index = 0;   // 1..5（Scatter 时为 0）
    int count = 0;        // 连续命中个数或 Scatter 个数
    int payout = 0;       // 本线派彩金额
    SlotSymbol symbol = SlotSymbol::kSeven;
    bool is_scatter = false;
};

// 持久化状态快照（供 NVS 存取与 UI 渲染只读使用）
struct SlotSaveState {
    int32_t balance = 1000;
    int32_t peak_balance = 1000;
    uint32_t total_spins = 0;
    uint16_t free_spins = 0;
    int32_t free_spin_bet = 0;
    uint8_t machine_type = static_cast<uint8_t>(SlotMachineType::kClassic777);
    uint8_t bet_index_777 = 1;    // 默认 BET 20
    uint8_t bet_index_5line = 0;  // 默认 BET 25（每线 5）
    bool auto_spin = false;
    bool sfx_enabled = true;
};

// 滚轮渲染态（每个滚轮位置、停止标记与过冲回弹偏移）
struct SlotReelView {
    bool spinning = false;
    bool tension = false;         // 是否正在听牌悬念延迟
    int stop_index = 0;           // 目标停轮索引（中心行对应条带下标）
    float scroll_px = 0.0f;       // 垂直像素滚动相位 [0, cell_h)
    float overshoot_px = 0.0f;    // 急停过冲回弹像素偏移（带正负衰减）
    std::array<SlotSymbol, 4> vis{};  // 最多 4 个可见符号（含滚动过渡顶格）
};

// 核心引擎类（无 ESP-IDF 依赖，可直接在主机端编译测试）
class SlotEngine {
public:
    static constexpr int kInitialBalance = 1000;
    static constexpr int kMaxReels = 5;
    static constexpr int kRows = 3;
    static constexpr int kNumPaylines = 5;
    static constexpr int kStripLen = 32;
    static constexpr int kMenuCount = 8;
    static constexpr int kAutoSpinMaxBatch = 50;

    static constexpr std::array<int, 4> kClassicBets = {10, 20, 50, 100};
    static constexpr std::array<int, 4> kVegasTotalBets = {25, 50, 100, 250};
    // 5 条 Las Vegas 标准赔付线：[0]=中横, [1]=上横, [2]=下横, [3]=V形, [4]=倒V形
    static constexpr std::array<std::array<int, 5>, 5> kVegasPaylines = {{
        {1, 1, 1, 1, 1},
        {0, 0, 0, 0, 0},
        {2, 2, 2, 2, 2},
        {0, 1, 2, 1, 0},
        {2, 1, 0, 1, 2},
    }};

    using RngFunc = std::function<uint32_t()>;

    SlotEngine();
    explicit SlotEngine(RngFunc rng);

    // 读入与导出存档状态
    void LoadState(const SlotSaveState& save);
    SlotSaveState ExportState() const;

    // 帧步进驱动（dt_ms 为距上一帧毫秒数）
    void Tick(uint32_t dt_ms);

    // 用户输入响应（按页面按键契约）
    SlotMenuAction OnBootClick();
    void OnBootDoubleClick();
    void OnKeyClick();
    void OnKeyDoubleClick();
    void OnKeyLongPress();

    // 直接动作控制（便于菜单及单元测试调用）
    bool StartSpin();
    void QuickStop();
    void NewGame();
    void SwitchMachine();
    void CycleBet();
    void ToggleAutoSpin();
    void ToggleSfx();
    void OnLeavePage();

    // 无动画即时判定一次旋转（主要用于 10 万次 RTP 蒙特卡洛测试）
    int SimulateSingleSpin(bool allow_free_spin_chain = true);

    // 固定滚轮网格直接算分（用于精确单测赔率表与连线边界）
    static int EvaluateClassic777Grid(const std::array<SlotSymbol, 3>& center_row,
                                      int total_bet,
                                      std::vector<SlotLineWin>* out_wins = nullptr);

    static int EvaluateVegas5LineGrid(const std::array<std::array<SlotSymbol, kRows>, kMaxReels>& grid,
                                      int total_bet,
                                      bool is_free_spin,
                                      int* out_free_awarded = nullptr,
                                      std::vector<SlotLineWin>* out_wins = nullptr);

    // 状态查询接口
    SlotMachineType machine_type() const { return machine_type_; }
    SlotState state() const { return state_; }
    SlotOverlay overlay() const { return overlay_; }
    int menu_cursor() const { return menu_cursor_; }
    int32_t balance() const { return balance_; }
    int32_t display_balance() const { return display_balance_; }
    int32_t peak_balance() const { return peak_balance_; }
    uint32_t total_spins() const { return total_spins_; }
    uint16_t free_spins() const { return free_spins_; }
    int32_t last_win() const { return last_win_; }
    int32_t last_bet() const { return last_bet_; }
    bool last_spin_was_free() const { return last_spin_was_free_; }
    bool auto_spin() const { return auto_spin_; }
    int auto_spins_left() const { return auto_spins_left_; }
    bool sfx_enabled() const { return sfx_enabled_; }
    bool is_big_win() const { return big_win_; }
    bool is_near_miss_active() const { return near_miss_active_; }
    int reel_count() const { return machine_type_ == SlotMachineType::kClassic777 ? 3 : 5; }
    int effective_bet() const;
    float lever_progress() const { return lever_progress_; }
    uint32_t anim_clock_ms() const { return anim_clock_ms_; }
    int active_win_highlight_index() const;
    const std::vector<SlotLineWin>& line_wins() const { return line_wins_; }
    const std::array<SlotReelView, kMaxReels>& reels() const { return reels_; }
    const std::array<std::array<SlotSymbol, kRows>, kMaxReels>& target_grid() const { return target_grid_; }
    const std::string& status_message() const { return status_message_; }

    // 提取并清空待播放音效与脏标记
    std::vector<SlotSfxEvent> DrainSfxEvents();
    bool ConsumeSaveDirty(bool* out_urgent = nullptr);
    bool ConsumeRenderDirty();
    bool IsAnimating() const;

    // 符号辅助名称
    static const char* SymbolName(SlotSymbol sym);
    static const uint8_t* GetClassicStrip(int reel);
    static const uint8_t* GetVegasStrip(int reel);

private:
    RngFunc rng_;
    uint32_t fallback_seed_ = 0x13572468u;

    SlotMachineType machine_type_ = SlotMachineType::kClassic777;
    SlotState state_ = SlotState::kIdle;
    SlotOverlay overlay_ = SlotOverlay::kNone;
    int menu_cursor_ = 0;

    int32_t balance_ = kInitialBalance;
    int32_t display_balance_ = kInitialBalance;
    int32_t peak_balance_ = kInitialBalance;
    uint32_t total_spins_ = 0;
    uint16_t free_spins_ = 0;
    uint16_t pending_free_award_ = 0;
    int32_t free_spin_bet_ = 0;

    uint8_t bet_index_777_ = 1;
    uint8_t bet_index_5line_ = 0;
    bool auto_spin_ = false;
    int auto_spins_left_ = 0;
    bool sfx_enabled_ = true;

    int32_t last_bet_ = 0;
    int32_t last_win_ = 0;
    int32_t win_start_balance_ = kInitialBalance;
    bool last_spin_was_free_ = false;
    bool big_win_ = false;
    bool near_miss_active_ = false;
    std::string status_message_;
    std::vector<SlotLineWin> line_wins_;

    // 滚轮与动画计时（采用单调累计像素位置确保精确落点且零回退跳帧）
    std::array<int, kMaxReels> target_stops_{};
    std::array<int, kMaxReels> visual_stops_{};
    std::array<int, kMaxReels> reel_start_stop_{};
    std::array<float, kMaxReels> reel_pos_px_{};
    std::array<float, kMaxReels> reel_target_px_{};
    std::array<float, kMaxReels> reel_base_speed_{};
    std::array<bool, kMaxReels> reel_stopped_{};
    std::array<uint32_t, kMaxReels> reel_bounce_ms_{};
    std::array<std::array<SlotSymbol, kRows>, kMaxReels> target_grid_{};
    std::array<SlotReelView, kMaxReels> reels_{};

    uint32_t state_elapsed_ms_ = 0;
    uint32_t auto_wait_ms_ = 0;
    uint32_t win_show_duration_ms_ = 0;
    uint32_t tick_sfx_accum_ms_ = 0;
    uint32_t coin_tick_accum_ms_ = 0;
    uint32_t anim_clock_ms_ = 0;
    float lever_progress_ = 0.0f;

    std::vector<SlotSfxEvent> sfx_queue_;
    bool save_dirty_ = false;
    bool save_urgent_ = false;
    bool render_dirty_ = true;

    uint32_t NextRandom();
    void EmitSfx(SlotSfxEvent ev);
    void MarkRenderDirty();
    void MarkSaveDirty(bool urgent = true);
    void PrepareIdleGrid();
    void PopulateVisualReel(int reel, int center_stop);
    void PrepareSpinTargets();
    void FinishAllReelsAndEnterWinShow();
    void EnterBankruptIfNeeded();
    void RefreshIdleStatusMessage();
    void FormatWinStatusMessage();
    SlotMenuAction ExecuteMenuSelection();
};

#endif  // SLOT_ENGINE_H_
