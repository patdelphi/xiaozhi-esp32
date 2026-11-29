/*
 * 程序说明：SlotEngine 主机端单元测试与 10 万次蒙特卡洛 RTP 验证程序
 * 编译运行示例：
 *   g++ -std=c++17 -O2 -I../../main/boards/waveshare/esp32-s3-rlcd-4.2/managers \
 *       test_slot_engine.cc ../../main/boards/waveshare/esp32-s3-rlcd-4.2/managers/slot_engine.cc \
 *       -o /tmp/test_slot_engine && /tmp/test_slot_engine
 */

#include "slot_engine.h"

#include <cassert>
#include <cstdio>
#include <vector>

namespace {

void TestClassic777Payouts() {
    std::vector<SlotLineWin> wins;

    assert(SlotEngine::EvaluateClassic777Grid(
               {SlotSymbol::kSeven, SlotSymbol::kSeven, SlotSymbol::kSeven}, 20, &wins) == 2000);
    assert(wins.size() == 1 && wins[0].line_index == 1 && wins[0].count == 3);

    assert(SlotEngine::EvaluateClassic777Grid(
               {SlotSymbol::kDiamond, SlotSymbol::kDiamond, SlotSymbol::kDiamond}, 20) == 800);
    assert(SlotEngine::EvaluateClassic777Grid(
               {SlotSymbol::kBell, SlotSymbol::kBell, SlotSymbol::kBell}, 10) == 200);
    assert(SlotEngine::EvaluateClassic777Grid(
               {SlotSymbol::kBar, SlotSymbol::kBar, SlotSymbol::kBar}, 10) == 150);
    assert(SlotEngine::EvaluateClassic777Grid(
               {SlotSymbol::kStar, SlotSymbol::kStar, SlotSymbol::kStar}, 10) == 100);
    assert(SlotEngine::EvaluateClassic777Grid(
               {SlotSymbol::kCherry, SlotSymbol::kCherry, SlotSymbol::kCherry}, 10) == 80);

    // 任意 2 个樱桃 x3，任意 1 个樱桃 x1
    assert(SlotEngine::EvaluateClassic777Grid(
               {SlotSymbol::kCherry, SlotSymbol::kBar, SlotSymbol::kCherry}, 20) == 60);
    assert(SlotEngine::EvaluateClassic777Grid(
               {SlotSymbol::kBar, SlotSymbol::kBell, SlotSymbol::kCherry}, 20) == 20);
    assert(SlotEngine::EvaluateClassic777Grid(
               {SlotSymbol::kBar, SlotSymbol::kBell, SlotSymbol::kStar}, 20) == 0);
    std::printf("[PASS] Classic 777 全赔率表测试\n");
}

void TestVegas5LinePayoutsAndFreeSpins() {
    // 构造固定 5x3 网格（每列使用互不相同的低值符号错开，确保不产生意外连线）
    auto make_blank = []() {
        static constexpr SlotSymbol kFill[5][3] = {
            {SlotSymbol::kCherry,  SlotSymbol::kBell,    SlotSymbol::kDiamond},
            {SlotSymbol::kStar,    SlotSymbol::kBar,     SlotSymbol::kSeven},
            {SlotSymbol::kBar,     SlotSymbol::kSeven,   SlotSymbol::kBell},
            {SlotSymbol::kDiamond, SlotSymbol::kStar,    SlotSymbol::kCherry},
            {SlotSymbol::kSeven,   SlotSymbol::kCherry,  SlotSymbol::kBar},
        };
        std::array<std::array<SlotSymbol, 3>, 5> g{};
        for (int c = 0; c < 5; ++c) {
            for (int r = 0; r < 3; ++r) {
                g[c][r] = kFill[c][r];
            }
        }
        return g;
    };

    // 测试 Line 1 (中横) WILD 百搭 7：WILD-7-7-7-BAR => 7x4 (x40 line bet = 40*5 = 200)
    {
        auto g = make_blank();
        g[0][1] = SlotSymbol::kWild;
        g[1][1] = SlotSymbol::kSeven;
        g[2][1] = SlotSymbol::kSeven;
        g[3][1] = SlotSymbol::kSeven;
        int free_cnt = 0;
        std::vector<SlotLineWin> wins;
        int win = SlotEngine::EvaluateVegas5LineGrid(g, 25, false, &free_cnt, &wins);
        assert(free_cnt == 0);
        assert(win == 200);
        assert(wins.size() == 1 && wins[0].line_index == 1 && wins[0].symbol == SlotSymbol::kSeven && wins[0].count == 4);
    }

    // 测试 Line 4 (V 形 [0,1,2,1,0]) 纯 WILD 5 连：150 * line_bet(5) = 750
    {
        auto g = make_blank();
        g[0][0] = SlotSymbol::kWild;
        g[1][1] = SlotSymbol::kWild;
        g[2][2] = SlotSymbol::kWild;
        g[3][1] = SlotSymbol::kWild;
        g[4][0] = SlotSymbol::kWild;
        std::vector<SlotLineWin> wins;
        int win = SlotEngine::EvaluateVegas5LineGrid(g, 25, false, nullptr, &wins);
        assert(win == 750);
    }

    // 测试 Line 5 (倒 V 形 [2,1,0,1,2]) 3 个 BAR + 3 个 FREE Scatter + Free Spin x2 倍率
    {
        auto g = make_blank();
        g[0][2] = SlotSymbol::kBar;
        g[1][1] = SlotSymbol::kBar;
        g[2][0] = SlotSymbol::kBar;
        // 放置 3 个 FREE 于其他格
        g[0][0] = SlotSymbol::kFree;
        g[2][2] = SlotSymbol::kFree;
        g[4][1] = SlotSymbol::kFree;
        int free_cnt = 0;
        // Free Spin 下：BARx3 = 6*(25/5)*2 = 60；Scatter 3个 = 2*25 = 50 -> 总计 110
        int win = SlotEngine::EvaluateVegas5LineGrid(g, 25, true, &free_cnt, nullptr);
        assert(free_cnt == 5);
        assert(win == 110);
    }

    // 测试小额余额 (<25) 比例缩容：余额 7 时 BELLx3(8x) 至少赔付 (8*7)/5 = 11
    {
        auto g = make_blank();
        g[0][0] = SlotSymbol::kBell;
        g[1][0] = SlotSymbol::kBell;
        g[2][0] = SlotSymbol::kBell;
        int win = SlotEngine::EvaluateVegas5LineGrid(g, 7, false, nullptr, nullptr);
        assert(win == 11);
    }

    std::printf("[PASS] Vegas 5 线赔付、WILD、Scatter 与小余额比例测试\n");
}

void TestBalanceZeroBankruptAndControls() {
    // 构造总是落到 S_ST / S_BA / S_DI 混合不中奖位置的 RNG
    SlotEngine engine([]() -> uint32_t { return 0; });
    assert(engine.balance() == 1000);
    assert(engine.effective_bet() == 20);  // Classic 777 默认第 2 档 20

    // 测试切到 5 线再切回 777，确认无误触发
    engine.OnKeyDoubleClick();
    assert(engine.machine_type() == SlotMachineType::kVegas5Line);
    assert(engine.effective_bet() == 25);
    engine.OnKeyDoubleClick();
    assert(engine.machine_type() == SlotMachineType::kClassic777);

    // 将余额降到 5（小于最低档 10），验证自动缩容押注 5 并可打到 0：先停轮展示 750ms 再弹破产
    SlotSaveState s = engine.ExportState();
    s.balance = 5;
    s.peak_balance = 1500;
    engine.LoadState(s);
    assert(engine.effective_bet() == 5);
    assert(engine.StartSpin());
    engine.OnBootClick();  // 旋转中短按急停
    assert(engine.balance() == 0);
    assert(engine.state() == SlotState::kWinShow);
    assert(engine.overlay() == SlotOverlay::kNone);
    for (int i = 0; i < 4; ++i) {
        engine.Tick(200);
    }
    assert(engine.overlay() == SlotOverlay::kBankrupt);
    assert(!engine.auto_spin());

    // 破产状态下短按 BOOT 开新局（回到 1000，总局数清零，保留历史最高）
    engine.OnBootClick();
    assert(engine.balance() == 1000);
    assert(engine.total_spins() == 0);
    assert(engine.overlay() == SlotOverlay::kNone);
    assert(engine.peak_balance() == 1500);

    // 验证 FREE Scatter 旋转中不提前剧透，停轮后再计入 free_spins，且有免费局时切 777 不误判破产
    {
        static constexpr uint32_t kFreeStops[5] = {4u, 11u, 8u, 0u, 0u};
        int seq_idx = 0;
        SlotEngine free_eng([&seq_idx]() -> uint32_t {
            return kFreeStops[(seq_idx++) % 5];
        });
        SlotSaveState fs = free_eng.ExportState();
        fs.balance = 25;
        fs.machine_type = static_cast<uint8_t>(SlotMachineType::kVegas5Line);
        free_eng.LoadState(fs);
        assert(free_eng.StartSpin());
        assert(free_eng.state() == SlotState::kSpinning);
        assert(free_eng.free_spins() == 0);  // 开转期间不能提前剧透
        free_eng.QuickStop();
        assert(free_eng.free_spins() == 5);  // 停轮后正式发放 5 次免费旋转

        // 模拟现金耗尽但仍持有免费旋转时切回 777
        SlotSaveState zero_cash = free_eng.ExportState();
        zero_cash.balance = 0;
        zero_cash.machine_type = static_cast<uint8_t>(SlotMachineType::kClassic777);
        free_eng.LoadState(zero_cash);
        assert(free_eng.overlay() == SlotOverlay::kNone);
        free_eng.OnBootClick();
        assert(free_eng.overlay() == SlotOverlay::kNone);  // 不应误入破产弹窗
    }

    // 验证 OnLeavePage 静默关闭自动拉杆且不残留点击音效
    engine.OnBootDoubleClick();
    assert(engine.auto_spin());
    engine.DrainSfxEvents();
    engine.OnLeavePage();
    assert(!engine.auto_spin());
    assert(engine.DrainSfxEvents().empty());

    // 验证 KEY 长按打开菜单 -> 切出回首页返回动作 kExitHome
    engine.OnKeyLongPress();
    assert(engine.overlay() == SlotOverlay::kMenu);
    assert(!engine.auto_spin());
    assert(engine.OnBootClick() == SlotMenuAction::kExitHome);
    assert(engine.overlay() == SlotOverlay::kNone);

    // 测试菜单第 2 项切到投屏 kExitCast
    engine.OnKeyLongPress();
    engine.OnKeyClick();
    assert(engine.OnBootClick() == SlotMenuAction::kExitCast);

    std::printf("[PASS] 资金归零、破产重开、免费旋转防剧透与按键状态机测试\n");
}

void TestMonteCarloRtp() {
    uint64_t state64 = 0x9E3779B97F4A7C15ULL;
    auto rng = [&state64]() -> uint32_t {
        state64 ^= state64 >> 12;
        state64 ^= state64 << 25;
        state64 ^= state64 >> 27;
        return static_cast<uint32_t>((state64 * 0x2545F4914F6CDD1DULL) >> 32);
    };

    constexpr int kSpins = 100000;

    // 1. Classic 777 10 万次模拟
    {
        SlotEngine engine(rng);
        SlotSaveState s;
        s.balance = 100000000;
        s.machine_type = static_cast<uint8_t>(SlotMachineType::kClassic777);
        s.bet_index_777 = 0;  // 10 per spin
        s.sfx_enabled = false;
        engine.LoadState(s);

        uint64_t total_bet = 0;
        uint64_t total_win = 0;
        for (int i = 0; i < kSpins; ++i) {
            total_bet += 10;
            total_win += engine.SimulateSingleSpin(false);
        }
        double rtp = static_cast<double>(total_win) / static_cast<double>(total_bet);
        std::printf("[INFO] Classic 777  100k spins RTP = %.2f%%\n", rtp * 100.0);
        assert(rtp >= 0.90 && rtp <= 1.02);
    }

    // 2. Vegas 5 线 10 万次模拟（含 Free Spins 连环派彩）
    {
        SlotEngine engine(rng);
        SlotSaveState s;
        s.balance = 100000000;
        s.machine_type = static_cast<uint8_t>(SlotMachineType::kVegas5Line);
        s.bet_index_5line = 0;  // 25 per spin
        s.sfx_enabled = false;
        engine.LoadState(s);

        uint64_t total_bet = 0;
        uint64_t total_win = 0;
        for (int i = 0; i < kSpins; ++i) {
            total_bet += 25;
            total_win += engine.SimulateSingleSpin(true);
        }
        double rtp = static_cast<double>(total_win) / static_cast<double>(total_bet);
        std::printf("[INFO] Vegas 5-Line 100k spins RTP = %.2f%%\n", rtp * 100.0);
        assert(rtp >= 0.90 && rtp <= 1.02);
    }

    std::printf("[PASS] 双机台 10 万次蒙特卡洛 RTP 验证通过\n");
}

}  // namespace

int main() {
    TestClassic777Payouts();
    TestVegas5LinePayoutsAndFreeSpins();
    TestBalanceZeroBankruptAndControls();
    TestMonteCarloRtp();
    return 0;
}
