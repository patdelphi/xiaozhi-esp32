/*
 * 程序说明：Waveshare ESP32-S3-RLCD-4.2 Las Vegas 老虎机核心引擎实现
 * 包含 Classic 777 与 Vegas 5 线复杂机台的虚拟滚轮表、赔付判定、听牌悬念、
 * 动画状态机、自动拉杆调度、资金归零重置与纯逻辑导出能力。
 */

#include "slot_engine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

// 符号简写常量，便于阅读 32-stop 拉斯维加斯虚拟滚轮条带
constexpr uint8_t S_7  = static_cast<uint8_t>(SlotSymbol::kSeven);
constexpr uint8_t S_DI = static_cast<uint8_t>(SlotSymbol::kDiamond);
constexpr uint8_t S_BE = static_cast<uint8_t>(SlotSymbol::kBell);
constexpr uint8_t S_BA = static_cast<uint8_t>(SlotSymbol::kBar);
constexpr uint8_t S_ST = static_cast<uint8_t>(SlotSymbol::kStar);
constexpr uint8_t S_CH = static_cast<uint8_t>(SlotSymbol::kCherry);
constexpr uint8_t S_WI = static_cast<uint8_t>(SlotSymbol::kWild);
constexpr uint8_t S_FR = static_cast<uint8_t>(SlotSymbol::kFree);

// Classic 777 32-stop 虚拟滚轮条带（精确数学期望 RTP = 97.36%）
// 轴 0/1: 7×2, DI×4, BE×6, BA×8, ST×9, CH×3 = 32
// 轴 2:   7×3, DI×5, BE×6, BA×6, ST×9, CH×3 = 32
constexpr uint8_t kClassicStrips[3][SlotEngine::kStripLen] = {
    {
        S_ST, S_BA, S_DI, S_BE, S_CH, S_ST, S_BA, S_BE,
        S_7,  S_ST, S_BA, S_DI, S_ST, S_BE, S_BA, S_CH,
        S_ST, S_BA, S_DI, S_BE, S_ST, S_BA, S_7,  S_BE,
        S_ST, S_BA, S_DI, S_CH, S_ST, S_BE, S_BA, S_ST
    },
    {
        S_BA, S_ST, S_BE, S_DI, S_ST, S_CH, S_BA, S_ST,
        S_BE, S_7,  S_BA, S_ST, S_DI, S_BE, S_ST, S_BA,
        S_CH, S_ST, S_BE, S_DI, S_BA, S_ST, S_BE, S_7,
        S_ST, S_BA, S_DI, S_ST, S_CH, S_BE, S_BA, S_ST
    },
    {
        S_ST, S_DI, S_BA, S_ST, S_BE, S_CH, S_ST, S_7,
        S_BE, S_ST, S_DI, S_BA, S_ST, S_BE, S_DI, S_CH,
        S_ST, S_7,  S_BA, S_BE, S_ST, S_DI, S_BA, S_ST,
        S_BE, S_CH, S_7,  S_ST, S_BA, S_DI, S_BE, S_BA
    },
};

// Vegas 5 线 32-stop 虚拟滚轮条带（含 WILD 百搭与 FREE Scatter，间距错开防单轴重叠）
// 符号权重设计保证 5 线连线 + WILD 替换 + Free Spins ×2 倍率的综合 RTP 处于 93%–99% 区间
constexpr uint8_t kVegasStrips[5][SlotEngine::kStripLen] = {
    // Reel 0: 7×2, DI×3, BE×4, BA×5, ST×7, CH×8, WI×1, FR×2 = 32
    {
        S_CH, S_ST, S_BA, S_CH, S_FR, S_BE, S_CH, S_DI,
        S_ST, S_CH, S_ST, S_BA, S_CH, S_7,  S_ST, S_BE,
        S_CH, S_BA, S_DI, S_ST, S_FR, S_CH, S_BE, S_BA,
        S_CH, S_WI, S_ST, S_7,  S_CH, S_DI, S_BE, S_BA
    },
    // Reel 1: 7×2, DI×3, BE×4, BA×5, ST×6, CH×8, WI×2, FR×2 = 32
    {
        S_ST, S_CH, S_BE, S_CH, S_BA, S_WI, S_CH, S_7,
        S_ST, S_DI, S_CH, S_FR, S_BA, S_ST, S_BE, S_CH,
        S_BA, S_DI, S_CH, S_ST, S_WI, S_CH, S_7,  S_BE,
        S_BA, S_CH, S_ST, S_FR, S_DI, S_BA, S_BE, S_ST
    },
    // Reel 2: 7×2, DI×3, BE×4, BA×5, ST×6, CH×7, WI×3, FR×2 = 32
    {
        S_CH, S_BA, S_ST, S_WI, S_CH, S_BE, S_DI, S_ST,
        S_FR, S_CH, S_BA, S_7,  S_CH, S_WI, S_ST, S_BE,
        S_CH, S_BA, S_DI, S_ST, S_CH, S_BE, S_7,  S_FR,
        S_BA, S_ST, S_WI, S_CH, S_DI, S_BE, S_BA, S_ST
    },
    // Reel 3: 7×2, DI×3, BE×4, BA×5, ST×6, CH×8, WI×2, FR×2 = 32
    {
        S_BA, S_CH, S_ST, S_DI, S_CH, S_FR, S_BE, S_ST,
        S_CH, S_BA, S_WI, S_CH, S_7,  S_ST, S_BE, S_CH,
        S_DI, S_BA, S_CH, S_ST, S_BE, S_FR, S_CH, S_BA,
        S_7,  S_ST, S_WI, S_CH, S_DI, S_BE, S_BA, S_ST
    },
    // Reel 4: 7×2, DI×3, BE×4, BA×5, ST×7, CH×8, WI×1, FR×2 = 32
    {
        S_ST, S_CH, S_BA, S_BE, S_CH, S_7,  S_ST, S_FR,
        S_CH, S_DI, S_BA, S_CH, S_CH, S_ST, S_BE, S_CH,
        S_BA, S_ST, S_DI, S_CH, S_BE, S_7,  S_ST, S_CH,
        S_FR, S_BA, S_WI, S_CH, S_DI, S_BE, S_BA, S_ST
    },
};

// 返回 Vegas 5 线各符号 3/4/5 连的每线倍率
int GetVegasSymbolLineMultiplier(SlotSymbol sym, int match_count) {
    if (match_count < 3 || match_count > 5) {
        return 0;
    }
    const int col = match_count - 3;
    switch (sym) {
        case SlotSymbol::kWild: {
            static constexpr int kPay[3] = {25, 60, 150};
            return kPay[col];
        }
        case SlotSymbol::kSeven: {
            static constexpr int kPay[3] = {15, 40, 100};
            return kPay[col];
        }
        case SlotSymbol::kDiamond: {
            static constexpr int kPay[3] = {10, 25, 60};
            return kPay[col];
        }
        case SlotSymbol::kBell: {
            static constexpr int kPay[3] = {8, 20, 45};
            return kPay[col];
        }
        case SlotSymbol::kBar: {
            static constexpr int kPay[3] = {6, 15, 35};
            return kPay[col];
        }
        case SlotSymbol::kStar: {
            static constexpr int kPay[3] = {4, 10, 20};
            return kPay[col];
        }
        case SlotSymbol::kCherry: {
            static constexpr int kPay[3] = {3, 6, 15};
            return kPay[col];
        }
        default:
            return 0;
    }
}

}  // namespace

SlotEngine::SlotEngine() {
    rng_ = [this]() -> uint32_t {
        uint32_t x = fallback_seed_;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        fallback_seed_ = x;
        return x;
    };
    PrepareIdleGrid();
    RefreshIdleStatusMessage();
}

SlotEngine::SlotEngine(RngFunc rng) : rng_(std::move(rng)) {
    if (!rng_) {
        rng_ = [this]() -> uint32_t {
            uint32_t x = fallback_seed_;
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            fallback_seed_ = x;
            return x;
        };
    }
    PrepareIdleGrid();
    RefreshIdleStatusMessage();
}

uint32_t SlotEngine::NextRandom() {
    return rng_();
}

void SlotEngine::EmitSfx(SlotSfxEvent ev) {
    if (sfx_enabled_) {
        sfx_queue_.push_back(ev);
    }
}

void SlotEngine::MarkRenderDirty() {
    render_dirty_ = true;
}

void SlotEngine::MarkSaveDirty(bool urgent) {
    save_dirty_ = true;
    if (urgent) {
        save_urgent_ = true;
    }
}

const uint8_t* SlotEngine::GetClassicStrip(int reel) {
    int idx = std::clamp(reel, 0, 2);
    return kClassicStrips[idx];
}

const uint8_t* SlotEngine::GetVegasStrip(int reel) {
    int idx = std::clamp(reel, 0, 4);
    return kVegasStrips[idx];
}

const char* SlotEngine::SymbolName(SlotSymbol sym) {
    switch (sym) {
        case SlotSymbol::kSeven:   return "7";
        case SlotSymbol::kDiamond: return "DIA";
        case SlotSymbol::kBell:    return "BEL";
        case SlotSymbol::kBar:     return "BAR";
        case SlotSymbol::kStar:    return "STR";
        case SlotSymbol::kCherry:  return "CHR";
        case SlotSymbol::kWild:    return "WLD";
        case SlotSymbol::kFree:    return "FRE";
        default:                   return "?";
    }
}

void SlotEngine::LoadState(const SlotSaveState& save) {
    balance_ = std::max<int32_t>(0, save.balance);
    display_balance_ = balance_;
    peak_balance_ = std::max<int32_t>(balance_, std::max<int32_t>(kInitialBalance, save.peak_balance));
    total_spins_ = save.total_spins;
    free_spins_ = save.free_spins;
    free_spin_bet_ = std::max<int32_t>(0, save.free_spin_bet);
    machine_type_ = (save.machine_type == static_cast<uint8_t>(SlotMachineType::kVegas5Line))
                        ? SlotMachineType::kVegas5Line
                        : SlotMachineType::kClassic777;
    bet_index_777_ = std::min<uint8_t>(save.bet_index_777, 3);
    bet_index_5line_ = std::min<uint8_t>(save.bet_index_5line, 3);
    auto_spin_ = save.auto_spin;
    auto_spins_left_ = auto_spin_ ? kAutoSpinMaxBatch : 0;
    sfx_enabled_ = save.sfx_enabled;

    state_ = SlotState::kIdle;
    overlay_ = (balance_ == 0 && free_spins_ == 0) ? SlotOverlay::kBankrupt : SlotOverlay::kNone;
    pending_free_award_ = 0;
    last_win_ = 0;
    last_bet_ = 0;
    line_wins_.clear();
    PrepareIdleGrid();
    RefreshIdleStatusMessage();
    MarkRenderDirty();
}

SlotSaveState SlotEngine::ExportState() const {
    SlotSaveState save;
    save.balance = balance_;
    save.peak_balance = peak_balance_;
    save.total_spins = total_spins_;
    save.free_spins = free_spins_;
    save.free_spin_bet = free_spin_bet_;
    save.machine_type = static_cast<uint8_t>(machine_type_);
    save.bet_index_777 = bet_index_777_;
    save.bet_index_5line = bet_index_5line_;
    save.auto_spin = auto_spin_;
    save.sfx_enabled = sfx_enabled_;
    return save;
}

int SlotEngine::effective_bet() const {
    if (machine_type_ == SlotMachineType::kVegas5Line && free_spins_ > 0) {
        return free_spin_bet_ > 0 ? free_spin_bet_ : kVegasTotalBets[bet_index_5line_];
    }
    if (balance_ <= 0) {
        return 0;
    }
    const int desired = (machine_type_ == SlotMachineType::kClassic777)
                            ? kClassicBets[bet_index_777_]
                            : kVegasTotalBets[bet_index_5line_];
    return std::min<int>(desired, balance_);
}

void SlotEngine::PopulateVisualReel(int reel, int center_stop) {
    const uint8_t* strip = (machine_type_ == SlotMachineType::kClassic777)
                               ? GetClassicStrip(reel)
                               : GetVegasStrip(reel);
    const int c = ((center_stop % kStripLen) + kStripLen) % kStripLen;
    const int above2 = (c - 2 + kStripLen) % kStripLen;
    const int above1 = (c - 1 + kStripLen) % kStripLen;
    const int below1 = (c + 1) % kStripLen;
    reels_[reel].stop_index = c;
    // vis[0]=中心上一格, vis[1]=中心格, vis[2]=中心下一格, vis[3]=滚动过渡预备顶格
    reels_[reel].vis[0] = static_cast<SlotSymbol>(strip[above1]);
    reels_[reel].vis[1] = static_cast<SlotSymbol>(strip[c]);
    reels_[reel].vis[2] = static_cast<SlotSymbol>(strip[below1]);
    reels_[reel].vis[3] = static_cast<SlotSymbol>(strip[above2]);
}

void SlotEngine::PrepareIdleGrid() {
    for (int r = 0; r < kMaxReels; ++r) {
        visual_stops_[r] = (r * 7) % kStripLen;
        target_stops_[r] = visual_stops_[r];
        reels_[r].spinning = false;
        reels_[r].tension = false;
        reels_[r].scroll_px = 0.0f;
        reels_[r].overshoot_px = 0.0f;
        PopulateVisualReel(r, visual_stops_[r]);
        for (int row = 0; row < kRows; ++row) {
            target_grid_[r][row] = reels_[r].vis[row];
        }
    }
}

void SlotEngine::RefreshIdleStatusMessage() {
    char buf[96];
    if (balance_ <= 0 && free_spins_ == 0) {
        std::snprintf(buf, sizeof(buf), "资金已归零，短按 BOOT 新开一局 (1000)");
    } else if (machine_type_ == SlotMachineType::kClassic777 && balance_ <= 0 && free_spins_ > 0) {
        std::snprintf(buf, sizeof(buf), "余额为0，双击KEY切5线用免费旋转(%u)",
                      static_cast<unsigned>(free_spins_));
    } else if (machine_type_ == SlotMachineType::kVegas5Line && free_spins_ > 0) {
        std::snprintf(buf, sizeof(buf), "免费旋转剩余 %u 次 (中奖 x2)",
                      static_cast<unsigned>(free_spins_));
    } else if (machine_type_ == SlotMachineType::kClassic777) {
        std::snprintf(buf, sizeof(buf), "777x100 钻x40 铃x20 BARx15  最高:%ld",
                      static_cast<long>(peak_balance_));
    } else {
        std::snprintf(buf, sizeof(buf), "5线含WILD百搭 3xFREE送5次免费  最高:%ld",
                      static_cast<long>(peak_balance_));
    }
    status_message_ = buf;
}

void SlotEngine::FormatWinStatusMessage() {
    char buf[96];
    if (last_win_ > 0) {
        if (!line_wins_.empty()) {
            const auto& top = line_wins_[0];
            if (top.is_scatter) {
                std::snprintf(buf, sizeof(buf), "SCATTER! +%ld  获免费旋转 剩余%u次",
                              static_cast<long>(last_win_), static_cast<unsigned>(free_spins_));
            } else if (line_wins_.size() > 1) {
                std::snprintf(buf, sizeof(buf), "共中 %u 线! 合计 +%ld  最高:%ld",
                              static_cast<unsigned>(line_wins_.size()),
                              static_cast<long>(last_win_),
                              static_cast<long>(peak_balance_));
            } else {
                std::snprintf(buf, sizeof(buf), "L%d %sx%d 命中! +%ld",
                              top.line_index, SymbolName(top.symbol), top.count,
                              static_cast<long>(last_win_));
            }
        } else {
            std::snprintf(buf, sizeof(buf), "恭喜中奖 +%ld!", static_cast<long>(last_win_));
        }
    } else if (balance_ == 0 && free_spins_ == 0) {
        std::snprintf(buf, sizeof(buf), "资金归零! 短按 BOOT 重开 (1000)");
    } else if (free_spins_ > 0) {
        std::snprintf(buf, sizeof(buf), "未中奖 · 免费旋转剩余 %u 次",
                      static_cast<unsigned>(free_spins_));
    } else {
        std::snprintf(buf, sizeof(buf), "差一点! 再拉一次试试 · 最高:%ld",
                      static_cast<long>(peak_balance_));
    }
    status_message_ = buf;
}

int SlotEngine::EvaluateClassic777Grid(const std::array<SlotSymbol, 3>& center_row,
                                       int total_bet,
                                       std::vector<SlotLineWin>* out_wins) {
    if (out_wins) out_wins->clear();
    if (total_bet <= 0) return 0;

    const SlotSymbol a = center_row[0];
    const SlotSymbol b = center_row[1];
    const SlotSymbol c = center_row[2];

    if (a == b && b == c) {
        int mult = 0;
        switch (a) {
            case SlotSymbol::kSeven:   mult = 100; break;
            case SlotSymbol::kDiamond: mult = 40;  break;
            case SlotSymbol::kBell:    mult = 20;  break;
            case SlotSymbol::kBar:     mult = 15;  break;
            case SlotSymbol::kStar:    mult = 10;  break;
            case SlotSymbol::kCherry:  mult = 8;   break;
            default: mult = 0; break;
        }
        if (mult > 0) {
            const int win = total_bet * mult;
            if (out_wins) {
                out_wins->push_back(SlotLineWin{1, 3, win, a, false});
            }
            return win;
        }
    }

    int cherries = 0;
    for (SlotSymbol s : center_row) {
        if (s == SlotSymbol::kCherry) {
            cherries++;
        }
    }
    if (cherries == 2) {
        const int win = total_bet * 3;
        if (out_wins) {
            out_wins->push_back(SlotLineWin{1, 2, win, SlotSymbol::kCherry, false});
        }
        return win;
    }
    if (cherries == 1) {
        const int win = total_bet * 1;
        if (out_wins) {
            out_wins->push_back(SlotLineWin{1, 1, win, SlotSymbol::kCherry, false});
        }
        return win;
    }
    return 0;
}

int SlotEngine::EvaluateVegas5LineGrid(const std::array<std::array<SlotSymbol, kRows>, kMaxReels>& grid,
                                       int total_bet,
                                       bool is_free_spin,
                                       int* out_free_awarded,
                                       std::vector<SlotLineWin>* out_wins) {
    if (out_free_awarded) *out_free_awarded = 0;
    if (out_wins) out_wins->clear();
    if (total_bet <= 0) return 0;

    int total_win = 0;
    const int free_mult = is_free_spin ? 2 : 1;

    // 1. 计算 5 条从左至右标准赔付线（WILD 可百搭除 FREE 外全部符号）
    for (int li = 0; li < kNumPaylines; ++li) {
        const auto& rows = kVegasPaylines[li];
        std::array<SlotSymbol, kMaxReels> line{};
        for (int r = 0; r < kMaxReels; ++r) {
            line[r] = grid[r][rows[r]];
        }

        // 先算纯 WILD 起头连数
        int pure_wild = 0;
        while (pure_wild < kMaxReels && line[pure_wild] == SlotSymbol::kWild) {
            pure_wild++;
        }
        int best_mult = GetVegasSymbolLineMultiplier(SlotSymbol::kWild, pure_wild);
        SlotSymbol best_sym = SlotSymbol::kWild;
        int best_cnt = pure_wild;

        // 再算 WILD + 首个普通符号的最长连续匹配
        if (pure_wild < kMaxReels) {
            const SlotSymbol anchor = line[pure_wild];
            if (anchor != SlotSymbol::kFree && anchor != SlotSymbol::kWild) {
                int run = 0;
                while (run < kMaxReels &&
                       (line[run] == anchor || line[run] == SlotSymbol::kWild)) {
                    run++;
                }
                const int sub_mult = GetVegasSymbolLineMultiplier(anchor, run);
                if (sub_mult > best_mult) {
                    best_mult = sub_mult;
                    best_sym = anchor;
                    best_cnt = run;
                }
            }
        }

        if (best_mult > 0) {
            // 总注在 25/50/100/250 时等于严格每线 5/10/20/50；若余额<25 则按比例缩放
            int line_payout = (best_mult * total_bet) / 5;
            if (line_payout < 1) {
                line_payout = 1;
            }
            line_payout *= free_mult;
            total_win += line_payout;
            if (out_wins) {
                out_wins->push_back(SlotLineWin{li + 1, best_cnt, line_payout, best_sym, false});
            }
        }
    }

    // 2. 统计全局 FREE Scatter（任意位置出现 3/4/5 个触发免费旋转与奖金）
    int free_cnt = 0;
    for (int r = 0; r < kMaxReels; ++r) {
        for (int row = 0; row < kRows; ++row) {
            if (grid[r][row] == SlotSymbol::kFree) {
                free_cnt++;
            }
        }
    }
    if (free_cnt >= 3) {
        int award = 0;
        int scatter_mult = 0;
        if (free_cnt == 3) {
            award = 5;
            scatter_mult = 2;
        } else if (free_cnt == 4) {
            award = 8;
            scatter_mult = 5;
        } else {
            award = 12;
            scatter_mult = 15;
        }
        const int scatter_win = total_bet * scatter_mult;
        total_win += scatter_win;
        if (out_free_awarded) {
            *out_free_awarded = award;
        }
        if (out_wins) {
            out_wins->push_back(SlotLineWin{0, free_cnt, scatter_win, SlotSymbol::kFree, true});
        }
    }

    return total_win;
}

void SlotEngine::PrepareSpinTargets() {
    const int n_reels = reel_count();
    near_miss_active_ = false;
    line_wins_.clear();
    last_win_ = 0;
    big_win_ = false;

    for (int r = 0; r < n_reels; ++r) {
        const int stop = static_cast<int>(NextRandom() % kStripLen);
        target_stops_[r] = stop;
        const uint8_t* strip = (machine_type_ == SlotMachineType::kClassic777)
                                   ? GetClassicStrip(r)
                                   : GetVegasStrip(r);
        for (int row = 0; row < kRows; ++row) {
            const int idx = (stop + row - 1 + kStripLen) % kStripLen;
            target_grid_[r][row] = static_cast<SlotSymbol>(strip[idx]);
        }
    }

    // 听牌悬念判断：最后一轴停轮前已出现两个 7 或两个 FREE
    if (machine_type_ == SlotMachineType::kClassic777) {
        near_miss_active_ = (target_grid_[0][1] == SlotSymbol::kSeven &&
                             target_grid_[1][1] == SlotSymbol::kSeven);
    } else {
        int free_before_last = 0;
        for (int r = 0; r < 4; ++r) {
            for (int row = 0; row < kRows; ++row) {
                if (target_grid_[r][row] == SlotSymbol::kFree) {
                    free_before_last++;
                }
            }
        }
        int max_7_streak = 0;
        for (int li = 0; li < kNumPaylines; ++li) {
            const auto& rows = kVegasPaylines[li];
            int s = 0;
            while (s < 4 && (target_grid_[s][rows[s]] == SlotSymbol::kSeven ||
                             target_grid_[s][rows[s]] == SlotSymbol::kWild)) {
                s++;
            }
            if (s > max_7_streak) max_7_streak = s;
        }
        near_miss_active_ = (free_before_last >= 2 || max_7_streak >= 3);
    }

    // 计算当前局中奖与免费旋转奖励（先算结果，停轮完成后结算展示）
    int awarded_free = 0;
    if (machine_type_ == SlotMachineType::kClassic777) {
        std::array<SlotSymbol, 3> center = {
            target_grid_[0][1],
            target_grid_[1][1],
            target_grid_[2][1],
        };
        last_win_ = EvaluateClassic777Grid(center, last_bet_, &line_wins_);
    } else {
        last_win_ = EvaluateVegas5LineGrid(
            target_grid_, last_bet_, last_spin_was_free_, &awarded_free, &line_wins_);
    }

    pending_free_award_ = static_cast<uint16_t>(std::max(0, awarded_free));
    big_win_ = (last_bet_ > 0 && last_win_ >= last_bet_ * 10);

    // 按当前 visual_stops_[r] 计算向下单调滚至 target_stops_[r] 的精确格数，彻底杜绝停轮回退跳帧
    constexpr int cell_h = 58;
    for (int r = 0; r < n_reels; ++r) {
        const int start_stop = ((visual_stops_[r] % kStripLen) + kStripLen) % kStripLen;
        const int delta = (start_stop - target_stops_[r] + kStripLen) % kStripLen;
        int min_steps = 12 + r * 4;
        if (r == n_reels - 1 && near_miss_active_) {
            min_steps += 4;
        }
        int steps = delta;
        while (steps < min_steps) {
            steps += kStripLen;
        }

        const float total_px = static_cast<float>(steps * cell_h);
        const float target_dur_s = 0.75f + static_cast<float>(r) * 0.25f;

        reel_start_stop_[r] = start_stop;
        reel_pos_px_[r] = 0.0f;
        reel_target_px_[r] = total_px;
        reel_base_speed_[r] = std::max(580.0f, total_px / target_dur_s);
        reel_stopped_[r] = false;
        reel_bounce_ms_[r] = 0;
        reels_[r].spinning = true;
        reels_[r].tension = false;
        reels_[r].scroll_px = 0.0f;
        reels_[r].overshoot_px = 0.0f;
    }
}

bool SlotEngine::StartSpin() {
    if (overlay_ == SlotOverlay::kBankrupt) {
        return false;
    }
    if (state_ != SlotState::kIdle && state_ != SlotState::kWinShow) {
        return false;
    }

    // 若从 WinShow 直接开始下一轮，先确保展示余额已追平真实余额
    display_balance_ = balance_;

    if (machine_type_ == SlotMachineType::kVegas5Line && free_spins_ > 0) {
        last_spin_was_free_ = true;
        last_bet_ = free_spin_bet_ > 0 ? free_spin_bet_ : kVegasTotalBets[bet_index_5line_];
        free_spins_--;
    } else {
        if (machine_type_ == SlotMachineType::kClassic777 && balance_ <= 0 && free_spins_ > 0) {
            auto_spin_ = false;
            status_message_ = "余额为0，双击KEY切5线用免费旋转";
            EmitSfx(SlotSfxEvent::kUiClick);
            MarkRenderDirty();
            MarkSaveDirty();
            return false;
        }
        const int bet = effective_bet();
        if (bet <= 0) {
            overlay_ = SlotOverlay::kBankrupt;
            auto_spin_ = false;
            EmitSfx(SlotSfxEvent::kBankrupt);
            RefreshIdleStatusMessage();
            MarkRenderDirty();
            MarkSaveDirty();
            return false;
        }
        last_spin_was_free_ = false;
        last_bet_ = bet;
        balance_ -= bet;
        display_balance_ = balance_;
    }

    total_spins_++;
    if (auto_spin_ && !last_spin_was_free_ && auto_spins_left_ > 0) {
        auto_spins_left_--;
    }
    PrepareSpinTargets();

    state_elapsed_ms_ = 0;
    tick_sfx_accum_ms_ = 0;
    coin_tick_accum_ms_ = 0;
    auto_wait_ms_ = 0;
    lever_progress_ = 0.0f;

    if (machine_type_ == SlotMachineType::kClassic777) {
        state_ = SlotState::kLeverPull;
        status_message_ = "拉下手柄，祝你好运!";
    } else {
        state_ = SlotState::kSpinning;
        status_message_ = last_spin_was_free_ ? "FREE SPIN 免费旋转中..." : "5 线滚轮旋转中...";
    }

    // 仅记录渲染脏，开转瞬间不写 Flash（改由停轮结算后统一节流存盘）
    EmitSfx(SlotSfxEvent::kLever);
    MarkRenderDirty();
    return true;
}

void SlotEngine::FinishAllReelsAndEnterWinShow() {
    const int n_reels = reel_count();
    for (int r = 0; r < n_reels; ++r) {
        reel_stopped_[r] = true;
        reels_[r].spinning = false;
        reels_[r].tension = false;
        reels_[r].scroll_px = 0.0f;
        reels_[r].overshoot_px = 0.0f;
        visual_stops_[r] = target_stops_[r];
        PopulateVisualReel(r, target_stops_[r]);
    }

    // 停轮后再结算免费旋转奖励，避免开转瞬间 HUD 提前剧透
    if (pending_free_award_ > 0) {
        free_spins_ = static_cast<uint16_t>(free_spins_ + pending_free_award_);
        if (free_spin_bet_ == 0) {
            free_spin_bet_ = last_bet_;
        }
        pending_free_award_ = 0;
    }

    win_start_balance_ = balance_;
    coin_tick_accum_ms_ = 0;
    if (last_win_ > 0) {
        balance_ += last_win_;
        if (balance_ > peak_balance_) {
            peak_balance_ = balance_;
        }
        const bool had_free_trigger = std::any_of(
            line_wins_.begin(), line_wins_.end(),
            [](const SlotLineWin& w) { return w.is_scatter; });
        if (had_free_trigger) {
            EmitSfx(SlotSfxEvent::kFreeTrigger);
        } else if (big_win_) {
            EmitSfx(SlotSfxEvent::kWinBig);
        } else {
            EmitSfx(SlotSfxEvent::kWinSmall);
        }
        win_show_duration_ms_ = big_win_ ? 2300u : 1500u;
    } else {
        display_balance_ = balance_;
        win_show_duration_ms_ = 750u;
    }

    if (machine_type_ == SlotMachineType::kVegas5Line && free_spins_ == 0) {
        free_spin_bet_ = 0;
    }

    state_ = SlotState::kWinShow;
    state_elapsed_ms_ = 0;
    auto_wait_ms_ = 0;
    FormatWinStatusMessage();
    // 归零时不立即遮挡落点画面，由 kWinShow 展示 750ms 后在 Tick() 中弹出破产弹窗；
    // 自动连续游玩期间延后节流存盘，手动局或归零立刻存盘
    const bool bankrupt_pending = (balance_ <= 0 && free_spins_ == 0);
    MarkRenderDirty();
    MarkSaveDirty(!auto_spin_ || bankrupt_pending);
}

void SlotEngine::EnterBankruptIfNeeded() {
    if (balance_ <= 0 && free_spins_ == 0 && state_ != SlotState::kLeverPull &&
        state_ != SlotState::kSpinning) {
        display_balance_ = 0;
        auto_spin_ = false;
        overlay_ = SlotOverlay::kBankrupt;
        EmitSfx(SlotSfxEvent::kBankrupt);
        RefreshIdleStatusMessage();
    }
}

void SlotEngine::QuickStop() {
    if (state_ == SlotState::kLeverPull) {
        state_ = SlotState::kSpinning;
        lever_progress_ = 0.0f;
    }
    if (state_ == SlotState::kSpinning) {
        EmitSfx(SlotSfxEvent::kStop);
        FinishAllReelsAndEnterWinShow();
    }
}

void SlotEngine::Tick(uint32_t dt_ms) {
    if (dt_ms == 0) return;
    if (dt_ms > 200) dt_ms = 200;

    anim_clock_ms_ += dt_ms;

    // 覆盖层打开时仅暂停自动拉杆，仍允许破产等界面保持稳定
    if (overlay_ != SlotOverlay::kNone) {
        return;
    }

    if (state_ == SlotState::kLeverPull) {
        state_elapsed_ms_ += dt_ms;
        const float t = static_cast<float>(state_elapsed_ms_) / 180.0f;
        lever_progress_ = (t < 0.55f) ? (t / 0.55f) : (1.0f - (t - 0.55f) / 0.45f);
        lever_progress_ = std::clamp(lever_progress_, 0.0f, 1.0f);
        MarkRenderDirty();

        if (state_elapsed_ms_ >= 180u) {
            lever_progress_ = 0.0f;
            state_ = SlotState::kSpinning;
            state_elapsed_ms_ = 0;
            status_message_ = "777 转轴加速滚动中...";
        }
        return;
    }

    if (state_ == SlotState::kSpinning) {
        state_elapsed_ms_ += dt_ms;
        tick_sfx_accum_ms_ += dt_ms;
        if (tick_sfx_accum_ms_ >= 120u) {
            tick_sfx_accum_ms_ = 0;
            EmitSfx(SlotSfxEvent::kTick);
        }

        const int n_reels = reel_count();
        // 与 slot_renderer.cc 中两种机台单格高度保持一致 (58 px)
        constexpr int cell_h = 58;
        constexpr float kDecelZonePx = 116.0f;     // 普通末段 2 格平滑减速区
        constexpr float kTensionZonePx = 232.0f;   // 听牌悬念最后 4 格慢转悬停感
        bool all_settled = true;

        for (int r = 0; r < n_reels; ++r) {
            if (!reel_stopped_[r]) {
                all_settled = false;
                const float remaining_px = reel_target_px_[r] - reel_pos_px_[r];
                float speed = reel_base_speed_[r];
                if (reels_[r].tension) {
                    if (remaining_px < kTensionZonePx) {
                        const float ratio = std::clamp(remaining_px / kTensionZonePx, 0.0f, 1.0f);
                        speed = 150.0f + (360.0f - 150.0f) * ratio;
                    } else {
                        speed = std::min(speed, 540.0f);
                    }
                } else if (remaining_px < kDecelZonePx) {
                    const float ratio = std::clamp(remaining_px / kDecelZonePx, 0.0f, 1.0f);
                    speed = 220.0f + (reel_base_speed_[r] - 220.0f) * ratio;
                }

                reel_pos_px_[r] = std::min(
                    reel_target_px_[r],
                    reel_pos_px_[r] + speed * (static_cast<float>(dt_ms) / 1000.0f));

                if (reel_pos_px_[r] >= reel_target_px_[r] - 0.01f) {
                    reel_pos_px_[r] = reel_target_px_[r];
                    reel_stopped_[r] = true;
                    reel_bounce_ms_[r] = 0;
                    visual_stops_[r] = target_stops_[r];
                    PopulateVisualReel(r, target_stops_[r]);
                    reels_[r].spinning = false;
                    reels_[r].tension = false;
                    reels_[r].scroll_px = 0.0f;
                    reels_[r].overshoot_px = 3.0f;
                    EmitSfx(SlotSfxEvent::kStop);

                    // 倒数第二轴停稳且最后一轴有听牌悬念时，触发悬念提示音与慢转标记
                    if (r == n_reels - 2 && near_miss_active_) {
                        reels_[n_reels - 1].tension = true;
                        status_message_ = "听牌悬念! 关注最后一轴...";
                        EmitSfx(SlotSfxEvent::kTension);
                    }
                } else {
                    const int passed = static_cast<int>(reel_pos_px_[r] / static_cast<float>(cell_h));
                    const int new_stop = (reel_start_stop_[r] - (passed % kStripLen) + kStripLen) % kStripLen;
                    if (new_stop != visual_stops_[r]) {
                        visual_stops_[r] = new_stop;
                        PopulateVisualReel(r, new_stop);
                    }
                    reels_[r].scroll_px = reel_pos_px_[r] - static_cast<float>(passed * cell_h);
                }
            } else {
                // 单向阻尼落定 110ms（仅从 +3px 平滑回到 0，绝不反向回缩）
                if (reel_bounce_ms_[r] < 110u) {
                    all_settled = false;
                    reel_bounce_ms_[r] += dt_ms;
                    const float p = std::min(1.0f, static_cast<float>(reel_bounce_ms_[r]) / 110.0f);
                    const float inv = 1.0f - p;
                    reels_[r].overshoot_px = 3.0f * inv * inv;
                } else {
                    reels_[r].overshoot_px = 0.0f;
                }
            }
        }

        MarkRenderDirty();
        if (all_settled) {
            FinishAllReelsAndEnterWinShow();
        }
        return;
    }

    if (state_ == SlotState::kWinShow) {
        state_elapsed_ms_ += dt_ms;

        // 余额数字按匀速节拍递增，大奖叠加清脆数币音效
        if (last_win_ > 0 && display_balance_ < balance_) {
            const uint32_t count_dur = big_win_ ? 950u : 380u;
            const float ratio = std::min(1.0f, static_cast<float>(state_elapsed_ms_) / static_cast<float>(count_dur));
            const int32_t target_disp =
                win_start_balance_ + static_cast<int32_t>(static_cast<float>(last_win_) * ratio);
            if (state_elapsed_ms_ >= count_dur) {
                display_balance_ = balance_;
            } else if (target_disp > display_balance_) {
                display_balance_ = std::min<int32_t>(balance_, target_disp);
            }
            if (big_win_ && display_balance_ < balance_ && state_elapsed_ms_ >= 420u) {
                coin_tick_accum_ms_ += dt_ms;
                if (coin_tick_accum_ms_ >= 140u) {
                    coin_tick_accum_ms_ = 0;
                    EmitSfx(SlotSfxEvent::kCoinTick);
                }
            }
            MarkRenderDirty();
        } else if (big_win_) {
            // 大奖金币雨下落维持 20 FPS 流畅刷新
            MarkRenderDirty();
        } else if (last_win_ > 0 && (state_elapsed_ms_ % 200u) < dt_ms) {
            // 普通中奖闪烁及多线明细轮播刷新
            MarkRenderDirty();
        }

        if (state_elapsed_ms_ >= win_show_duration_ms_) {
            display_balance_ = balance_;
            if (auto_spin_ && (free_spins_ > 0 || (balance_ > 0 && auto_spins_left_ > 0))) {
                StartSpin();
                return;
            }
            if (auto_spin_ && balance_ > 0 && auto_spins_left_ <= 0) {
                auto_spin_ = false;
                auto_spins_left_ = 0;
                state_ = SlotState::kIdle;
                status_message_ = "自动50局已完成，双击BOOT继续";
                MarkRenderDirty();
                MarkSaveDirty(true);
                return;
            }
            if (balance_ == 0 && free_spins_ == 0) {
                EnterBankruptIfNeeded();
            } else {
                state_ = SlotState::kIdle;
                MarkRenderDirty();
            }
        }
        return;
    }

    // kIdle 状态若已开启自动拉杆，则短暂停顿后自动开局
    if (state_ == SlotState::kIdle && auto_spin_) {
        auto_wait_ms_ += dt_ms;
        if (auto_wait_ms_ >= 600u) {
            auto_wait_ms_ = 0;
            StartSpin();
        }
    }
}

int SlotEngine::active_win_highlight_index() const {
    if (line_wins_.empty()) return -1;
    return static_cast<int>((anim_clock_ms_ / 700u) % line_wins_.size());
}

bool SlotEngine::IsAnimating() const {
    if (overlay_ != SlotOverlay::kNone) {
        return false;
    }
    return state_ == SlotState::kLeverPull ||
           state_ == SlotState::kSpinning ||
           state_ == SlotState::kWinShow ||
           auto_spin_;
}

void SlotEngine::NewGame() {
    balance_ = kInitialBalance;
    display_balance_ = kInitialBalance;
    total_spins_ = 0;
    if (peak_balance_ < kInitialBalance) {
        peak_balance_ = kInitialBalance;
    }
    free_spins_ = 0;
    pending_free_award_ = 0;
    free_spin_bet_ = 0;
    last_win_ = 0;
    last_bet_ = 0;
    big_win_ = false;
    auto_spin_ = false;
    auto_spins_left_ = 0;
    line_wins_.clear();
    overlay_ = SlotOverlay::kNone;
    state_ = SlotState::kIdle;
    PrepareIdleGrid();
    RefreshIdleStatusMessage();
    EmitSfx(SlotSfxEvent::kUiClick);
    MarkRenderDirty();
    MarkSaveDirty();
}

void SlotEngine::OnLeavePage() {
    if (auto_spin_) {
        auto_spin_ = false;
        auto_spins_left_ = 0;
        auto_wait_ms_ = 0;
        MarkSaveDirty();
    }
}

void SlotEngine::SwitchMachine() {
    if (state_ == SlotState::kLeverPull || state_ == SlotState::kSpinning) {
        return;
    }
    machine_type_ = (machine_type_ == SlotMachineType::kClassic777)
                        ? SlotMachineType::kVegas5Line
                        : SlotMachineType::kClassic777;
    state_ = SlotState::kIdle;
    last_win_ = 0;
    line_wins_.clear();
    PrepareIdleGrid();
    RefreshIdleStatusMessage();
    EmitSfx(SlotSfxEvent::kUiClick);
    MarkRenderDirty();
    MarkSaveDirty();
}

void SlotEngine::CycleBet() {
    if (state_ == SlotState::kLeverPull || state_ == SlotState::kSpinning) {
        return;
    }
    if (machine_type_ == SlotMachineType::kClassic777) {
        bet_index_777_ = static_cast<uint8_t>((bet_index_777_ + 1) % 4);
    } else {
        bet_index_5line_ = static_cast<uint8_t>((bet_index_5line_ + 1) % 4);
    }
    RefreshIdleStatusMessage();
    EmitSfx(SlotSfxEvent::kUiClick);
    MarkRenderDirty();
    MarkSaveDirty();
}

void SlotEngine::ToggleAutoSpin() {
    if (overlay_ == SlotOverlay::kBankrupt) {
        return;
    }
    auto_spin_ = !auto_spin_;
    auto_spins_left_ = auto_spin_ ? kAutoSpinMaxBatch : 0;
    auto_wait_ms_ = 0;
    if (auto_spin_ && (state_ == SlotState::kIdle || state_ == SlotState::kWinShow)) {
        StartSpin();
    } else {
        EmitSfx(SlotSfxEvent::kUiClick);
        MarkRenderDirty();
        MarkSaveDirty();
    }
}

void SlotEngine::ToggleSfx() {
    sfx_enabled_ = !sfx_enabled_;
    if (sfx_enabled_) {
        EmitSfx(SlotSfxEvent::kUiClick);
    }
    MarkRenderDirty();
    MarkSaveDirty();
}

SlotMenuAction SlotEngine::ExecuteMenuSelection() {
    switch (menu_cursor_) {
        case 0:  // 游戏音效开关（常用开关置顶：长按KEY+短按BOOT两步静音）
            ToggleSfx();
            return SlotMenuAction::kNone;
        case 1:  // 切换机台
            overlay_ = SlotOverlay::kNone;
            SwitchMachine();
            return SlotMenuAction::kNone;
        case 2:  // 自动拉杆开关
            overlay_ = SlotOverlay::kNone;
            ToggleAutoSpin();
            return SlotMenuAction::kNone;
        case 3:  // 新开一局 (1000)
            NewGame();
            return SlotMenuAction::kNone;
        case 4:  // 查看赔率表
            overlay_ = SlotOverlay::kPaytable;
            EmitSfx(SlotSfxEvent::kUiClick);
            MarkRenderDirty();
            return SlotMenuAction::kNone;
        case 5:  // 退出回小智首页
            overlay_ = SlotOverlay::kNone;
            auto_spin_ = false;
            auto_spins_left_ = 0;
            EmitSfx(SlotSfxEvent::kUiClick);
            MarkRenderDirty();
            MarkSaveDirty();
            return SlotMenuAction::kExitHome;
        case 6:  // 切到无线投屏
            overlay_ = SlotOverlay::kNone;
            auto_spin_ = false;
            auto_spins_left_ = 0;
            EmitSfx(SlotSfxEvent::kUiClick);
            MarkRenderDirty();
            MarkSaveDirty();
            return SlotMenuAction::kExitCast;
        case 7:  // 返回游戏
        default:
            overlay_ = (balance_ == 0 && free_spins_ == 0) ? SlotOverlay::kBankrupt : SlotOverlay::kNone;
            EmitSfx(SlotSfxEvent::kUiClick);
            MarkRenderDirty();
            return SlotMenuAction::kNone;
    }
}

SlotMenuAction SlotEngine::OnBootClick() {
    if (overlay_ == SlotOverlay::kMenu) {
        return ExecuteMenuSelection();
    }
    if (overlay_ == SlotOverlay::kPaytable) {
        overlay_ = SlotOverlay::kNone;
        EmitSfx(SlotSfxEvent::kUiClick);
        MarkRenderDirty();
        return SlotMenuAction::kNone;
    }
    if (overlay_ == SlotOverlay::kBankrupt) {
        NewGame();
        return SlotMenuAction::kNone;
    }

    if (state_ == SlotState::kLeverPull || state_ == SlotState::kSpinning) {
        QuickStop();
        return SlotMenuAction::kNone;
    }

    if (auto_spin_) {
        auto_spin_ = false;
        auto_spins_left_ = 0;
        EmitSfx(SlotSfxEvent::kUiClick);
        MarkRenderDirty();
        MarkSaveDirty();
        return SlotMenuAction::kNone;
    }

    StartSpin();
    return SlotMenuAction::kNone;
}

void SlotEngine::OnBootDoubleClick() {
    if (overlay_ == SlotOverlay::kNone) {
        ToggleAutoSpin();
    }
}

void SlotEngine::OnKeyClick() {
    if (overlay_ == SlotOverlay::kMenu) {
        menu_cursor_ = (menu_cursor_ + 1) % kMenuCount;
        EmitSfx(SlotSfxEvent::kUiClick);
        MarkRenderDirty();
        return;
    }
    if (overlay_ == SlotOverlay::kPaytable) {
        overlay_ = SlotOverlay::kNone;
        EmitSfx(SlotSfxEvent::kUiClick);
        MarkRenderDirty();
        return;
    }
    if (overlay_ == SlotOverlay::kBankrupt) {
        return;
    }
    CycleBet();
}

void SlotEngine::OnKeyDoubleClick() {
    if (overlay_ == SlotOverlay::kMenu || overlay_ == SlotOverlay::kPaytable) {
        overlay_ = (balance_ == 0 && free_spins_ == 0) ? SlotOverlay::kBankrupt : SlotOverlay::kNone;
        EmitSfx(SlotSfxEvent::kUiClick);
        MarkRenderDirty();
        return;
    }
    if (overlay_ == SlotOverlay::kBankrupt) {
        return;
    }
    SwitchMachine();
}

void SlotEngine::OnKeyLongPress() {
    if (overlay_ == SlotOverlay::kMenu || overlay_ == SlotOverlay::kPaytable) {
        overlay_ = (balance_ == 0 && free_spins_ == 0) ? SlotOverlay::kBankrupt : SlotOverlay::kNone;
        EmitSfx(SlotSfxEvent::kUiClick);
        MarkRenderDirty();
        return;
    }
    // 旋转中长按打开菜单前先快速停轮，避免卡在旋转态
    if (state_ == SlotState::kLeverPull || state_ == SlotState::kSpinning) {
        FinishAllReelsAndEnterWinShow();
    }
    auto_spin_ = false;
    auto_spins_left_ = 0;
    menu_cursor_ = 0;
    overlay_ = SlotOverlay::kMenu;
    EmitSfx(SlotSfxEvent::kUiClick);
    MarkRenderDirty();
}

int SlotEngine::SimulateSingleSpin(bool allow_free_spin_chain) {
    if (!StartSpin()) {
        return 0;
    }
    FinishAllReelsAndEnterWinShow();
    int total_payout = last_win_;
    if (allow_free_spin_chain && machine_type_ == SlotMachineType::kVegas5Line) {
        int guard = 0;
        while (free_spins_ > 0 && guard < 100) {
            guard++;
            if (!StartSpin()) break;
            FinishAllReelsAndEnterWinShow();
            total_payout += last_win_;
        }
    }
    state_ = SlotState::kIdle;
    display_balance_ = balance_;
    return total_payout;
}

std::vector<SlotSfxEvent> SlotEngine::DrainSfxEvents() {
    std::vector<SlotSfxEvent> out;
    out.swap(sfx_queue_);
    return out;
}

bool SlotEngine::ConsumeSaveDirty(bool* out_urgent) {
    const bool dirty = save_dirty_;
    if (out_urgent) {
        *out_urgent = save_urgent_;
    }
    save_dirty_ = false;
    save_urgent_ = false;
    return dirty;
}

bool SlotEngine::ConsumeRenderDirty() {
    const bool dirty = render_dirty_;
    render_dirty_ = false;
    return dirty;
}
