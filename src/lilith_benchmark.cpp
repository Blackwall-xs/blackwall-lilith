// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lilith_benchmark.hpp"

#include "lilith_compat_ini.hpp"
#include "lilith_json.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <system_error>

namespace lilith {

namespace {

std::string SanitizeLabel(std::string s) {
    for (char& c : s) {
        if (c == ':' || c == ',' || c == '=' || c == '\r' || c == '\n' || c == '\t') c = ' ';
    }
    std::string out;
    bool last_space = false;
    for (char c : s) {
        if (c == ' ') {
            if (!last_space && !out.empty()) out += ' ';
            last_space = true;
        } else {
            out += c;
            last_space = false;
        }
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.size() > 48) out.resize(48);
    if (out.empty()) out = "variant";
    return out;
}

std::map<std::string, std::string> EnvMap(const std::vector<std::pair<std::string, std::string>>& env) {
    std::map<std::string, std::string> out;
    for (const auto& kv : env) out[kv.first] = kv.second;
    return out;
}

bool SkipVariantEnvKey(const std::string& key) {
    if (key.rfind("BWCOMPAT_", 0) != 0) return true;
    if (key.rfind("BWCOMPAT_BENCH_", 0) == 0) return true;
    if (key.find("_DIR") != std::string::npos || key.find("_PATH") != std::string::npos) return true;
    return false;
}

std::string QuoteArg(const std::string& a) {
    if (!a.empty() && a.find_first_of(" \t\"") == std::string::npos) return a;
    std::string out = "\"";
    for (char c : a) {
        if (c == '"') out += '\\';
        out += c;
    }
    out += '"';
    return out;
}

std::string FormatOneDecimal(double v) {
    std::ostringstream oss;
    oss.setf(std::ios::fixed);
    oss.precision(1);
    oss << v;
    return oss.str();
}

const json::Value* FindObj(const json::Value& obj, const char* key) {
    if (!obj.IsObject()) return nullptr;
    const json::Value* v = obj.Find(key);
    return (v != nullptr && v->IsObject()) ? v : nullptr;
}

const json::Value* FindArr(const json::Value& obj, const char* key) {
    if (!obj.IsObject()) return nullptr;
    const json::Value* v = obj.Find(key);
    return (v != nullptr && v->IsArray()) ? v : nullptr;
}

std::string StrOr(const json::Value& obj, const char* key, const std::string& fallback = {}) {
    if (!obj.IsObject()) return fallback;
    const json::Value* v = obj.Find(key);
    return (v != nullptr && v->IsString()) ? v->string_val : fallback;
}

double AsNum(const json::Value& v) {
    return v.type == json::Type::kDouble ? v.double_val : static_cast<double>(v.int_val);
}

double NumOr(const json::Value& obj, const char* key, double fallback = 0.0) {
    if (!obj.IsObject()) return fallback;
    const json::Value* v = obj.Find(key);
    return (v != nullptr && v->IsNumber()) ? AsNum(*v) : fallback;
}

std::int64_t IntOr(const json::Value& obj, const char* key, std::int64_t fallback = 0) {
    if (!obj.IsObject()) return fallback;
    const json::Value* v = obj.Find(key);
    return (v != nullptr && v->IsNumber()) ? v->AsIntOr(fallback) : fallback;
}

}  // namespace

std::string BenchMetricRun::FileStem() const {
    return (label.empty() ? std::string("run") : label) + "-r" + std::to_string(round);
}

std::vector<BenchVariant> BuildBenchmarkVariants(
    const LauncherConfig& base_cfg,
    const std::vector<std::string>& profile_names,
    const std::vector<std::string>& preset_ids,
    const std::filesystem::path& data_root) {
    std::vector<BenchVariant> out;
    const std::filesystem::path logs_dir = data_root / "logs";
    const auto base_env = EnvMap(BuildChildEnvironment(base_cfg, CaptureProcessEnvironment(), logs_dir).env);

    out.push_back({"current", "current"});

    if (profile_names.empty() && preset_ids.empty()) return out;
    const std::vector<std::string> profiles = profile_names.empty() ? std::vector<std::string>{""} : profile_names;
    const std::vector<std::string> presets = preset_ids.empty() ? std::vector<std::string>{""} : preset_ids;

    std::set<std::string> seen_labels;
    seen_labels.insert("current");
    for (const auto& prof : profiles) {
        if (prof == "Default") continue;
        for (const auto& preset : presets) {
            LauncherConfig cand = base_cfg;
            if (!prof.empty()) {
                std::string lerr;
                if (!LoadNamedProfile(data_root, prof, cand, lerr)) continue;
            }
            if (!preset.empty()) ApplyCompatibilityPreset(cand, preset);
            const auto venv = EnvMap(BuildChildEnvironment(cand, CaptureProcessEnvironment(), logs_dir).env);
            std::vector<std::string> pairs;
            for (const auto& kv : venv) {
                if (SkipVariantEnvKey(kv.first)) continue;
                auto bit = base_env.find(kv.first);
                if (bit == base_env.end() || bit->second != kv.second) {
                    pairs.push_back(kv.first + "=" + kv.second);
                }
            }
            std::string label = prof.empty() ? preset : (prof + (preset.empty() ? "" : " + " + preset));
            label = SanitizeLabel(label);
            if (!seen_labels.insert(label).second) continue;
            std::string spec = label;
            if (!pairs.empty()) {
                spec += ":";
                for (std::size_t i = 0; i < pairs.size(); ++i) {
                    if (i > 0) spec += ",";
                    spec += pairs[i];
                }
            }
            out.push_back({label, spec});
        }
    }
    return out;
}

StageCommand BuildBenchmarkCommand(
    const LauncherConfig& cfg,
    const BenchmarkOptions& opts,
    const std::filesystem::path& out_dir,
    const std::vector<std::string>& variant_specs) {
    StageCommand cmd;
    cmd.stage = LaunchStage::kPlay;  // Reuses the play completion path.
    cmd.executable = cfg.runner_path;
    auto push = [&](const std::string& a) { cmd.args.push_back(a); };
    push("benchmark");
    if (!cfg.package_dir.empty()) {
        push("--game");
        push(cfg.package_dir);
    }
    push("--warmup");
    push(std::to_string((std::max)(1, opts.warmup_s)));
    push("--measure");
    push(std::to_string((std::max)(1, opts.measure_s)));
    push("--rounds");
    push(std::to_string((std::max)(1, opts.rounds)));
    push("--out");
    push(out_dir.string());
    if (opts.keep_frame_limit) push("--keep-frame-limit");
    if (!opts.stress.empty() && opts.stress != "none") {
        push("--stress");
        push(opts.stress);
    }
    if (opts.visual_quality_enabled && opts.visual_quality > 0.0) {
        push("--visual-quality");
        push(FormatOneDecimal(opts.visual_quality));
    }
    if (!cfg.compat_upscaler.empty() && cfg.compat_upscaler != "off") {
        push("--upscaler");
        push(cfg.compat_upscaler);
    }
    if (!cfg.compat_frame_generator.empty()) {
        push("--frame-generation");
        push(cfg.compat_frame_generator);
    }
    if (!cfg.compat_resolution.empty() && cfg.compat_resolution != "auto") {
        push("--resolution");
        push(cfg.compat_resolution);
    }
    for (const auto& spec : variant_specs) {
        if (spec.empty()) continue;
        push("--variant");
        push(spec);
    }
    cmd.command_line = QuoteArg(cmd.executable);
    for (const auto& a : cmd.args) {
        cmd.command_line += " ";
        cmd.command_line += QuoteArg(a);
    }
    return cmd;
}

bool BenchProgress::FeedLine(std::string_view raw) {
    // Runtime prints: "[done/total] label round N: warmup Xs, measure Ys..."
    std::size_t b = 0;
    while (b < raw.size() && (raw[b] == ' ' || raw[b] == '\t' || raw[b] == '\r' || raw[b] == '\n')) ++b;
    if (b >= raw.size() || raw[b] != '[') return false;
    std::size_t e = raw.find(']', b);
    if (e == std::string_view::npos) return false;
    const std::string_view inside = raw.substr(b + 1, e - b - 1);
    const std::size_t slash = inside.find('/');
    if (slash == std::string_view::npos) return false;
    std::uint64_t d = 0, t = 0;
    auto parse_u64 = [](std::string_view sv, std::uint64_t& out) {
        if (sv.empty()) return false;
        std::uint64_t v = 0;
        for (char c : sv) {
            if (c < '0' || c > '9') return false;
            v = v * 10 + static_cast<std::uint64_t>(c - '0');
        }
        out = v;
        return true;
    };
    if (!parse_u64(inside.substr(0, slash), d) || !parse_u64(inside.substr(slash + 1), t)) return false;
    done = d;
    total = t;
    saw_line = true;

    std::string_view rest = raw.substr(e + 1);
    while (!rest.empty() && rest.front() == ' ') rest.remove_prefix(1);
    const std::size_t rk = rest.find(" round ");
    if (rk != std::string_view::npos) {
        label = std::string(rest.substr(0, rk));
        std::string_view rv = rest.substr(rk + 7);
        int r = 0;
        bool any = false;
        while (!rv.empty() && rv.front() >= '0' && rv.front() <= '9') {
            r = r * 10 + (rv.front() - '0');
            rv.remove_prefix(1);
            any = true;
        }
        round = any ? r : 0;
    } else {
        label = std::string(rest.substr(0, rest.find(':')));
    }
    return true;
}

bool ParseBenchmarkJson(const std::string& text, BenchmarkReport& out) {
    out = BenchmarkReport{};
    json::Value root;
    std::string perr;
    if (!json::Parse(text, root, perr) || !root.IsObject()) {
        out.error = "Benchmark report is not valid JSON.";
        return false;
    }
    out.schema = StrOr(root, "schema");
    if (out.schema != "bwcompat.benchmark.v1") {
        out.error = "Unexpected benchmark schema: " + (out.schema.empty() ? std::string("(missing)") : out.schema);
        return false;
    }
    if (const json::Value* prov = FindObj(root, "provenance"); prov != nullptr) {
        out.runtime_version = StrOr(*prov, "runtime_version");
        out.runtime_commit = StrOr(*prov, "runtime_commit");
        out.exporter_version = StrOr(*prov, "exporter_version");
        out.gpu = StrOr(*prov, "gpu");
        out.driver = StrOr(*prov, "driver");
        out.upscaler = StrOr(*prov, "upscaler");
        out.frame_generation = StrOr(*prov, "frame_generation");
        out.stress = StrOr(*prov, "stress");
        if (const json::Value* kf = prov->Find("keep_frame_limit"); kf != nullptr && kf->IsBool()) {
            out.keep_frame_limit = kf->bool_val;
        }
        if (const json::Value* res = FindObj(*prov, "resolution"); res != nullptr) {
            out.resolution = std::to_string(IntOr(*res, "width")) + "x" + std::to_string(IntOr(*res, "height"));
        }
    }
    if (const json::Value* sum = FindObj(root, "summary"); sum != nullptr) {
        const json::Value* vqm = sum->Find("visual_quality_measured");
        out.visual_quality_measured = (vqm != nullptr && vqm->IsBool()) ? vqm->bool_val : false;
        auto best = [&](const char* key, std::string& label_out, double& val_out) {
            if (const json::Value* b = FindObj(*sum, key); b != nullptr) {
                label_out = StrOr(*b, "run");
                val_out = NumOr(*b, "value");
            }
        };
        best("best_effective_fps", out.best_fps_run, out.best_fps);
        best("best_effective_low_1pct", out.best_low_run, out.best_low_fps);
        best("best_pacing_jitter_ms", out.best_pacing_run, out.best_pacing_jitter_ms);
    }
    if (const json::Value* runs = FindArr(root, "runs"); runs != nullptr) {
        for (const auto& rv : runs->array_val) {
            if (!rv.IsObject()) continue;
            BenchMetricRun run;
            run.label = StrOr(rv, "label");
            run.round = static_cast<int>(IntOr(rv, "round"));
            run.rank = static_cast<int>(IntOr(rv, "rank"));
            run.score = NumOr(rv, "score");
            if (const json::Value* v = rv.Find("valid"); v != nullptr && v->IsBool()) run.valid = v->bool_val;
            if (const json::Value* ir = FindArr(rv, "invalid_reasons"); ir != nullptr) {
                for (const auto& reason : ir->array_val) {
                    if (reason.IsString()) run.invalid_reasons.push_back(reason.string_val);
                }
            }
            if (const json::Value* vq = rv.Find("visual_quality"); vq != nullptr && vq->IsNumber()) {
                run.has_visual_quality = true;
                run.visual_quality = AsNum(*vq);
            }
            if (const json::Value* m = FindObj(rv, "metrics"); m != nullptr) {
                run.avg_fps = NumOr(*m, "avg_fps");
                run.low_1pct_fps = NumOr(*m, "low_1pct_fps");
                run.effective_fps = NumOr(*m, "effective_fps");
                run.effective_low_1pct_fps = NumOr(*m, "effective_low_1pct_fps");
                run.jitter_ms = NumOr(*m, "jitter_ms");
                run.p95_delta_ms = NumOr(*m, "p95_delta_ms");
                run.max_frame_ms = NumOr(*m, "max_frame_ms");
                run.cpu_ms_avg = NumOr(*m, "cpu_ms_avg");
                run.gpu_ms_avg = NumOr(*m, "gpu_ms_avg");
                run.peak_vram_mb = NumOr(*m, "peak_vram_mb");
                run.hitch_count = IntOr(*m, "hitch_count");
                run.frames = IntOr(*m, "frames");
                run.generated_frames = IntOr(*m, "generated_frames");
            }
            out.runs.push_back(std::move(run));
        }
    }
    out.parsed = true;
    return true;
}

bool LoadBenchmarkReport(const std::filesystem::path& json_path, BenchmarkReport& out) {
    std::ifstream ifs(json_path, std::ios::binary);
    if (!ifs.is_open()) {
        out = BenchmarkReport{};
        out.error = "Benchmark report not found.";
        return false;
    }
    std::string text((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    return ParseBenchmarkJson(text, out);
}

std::vector<double> ParseBenchFrameIntervalsMs(const std::filesystem::path& bench_file) {
    std::vector<double> out;
    std::ifstream ifs(bench_file, std::ios::binary);
    if (!ifs.is_open()) return out;
    std::string line;
    while (std::getline(ifs, line)) {
        if (line.rfind("intervals_us=", 0) != 0) continue;
        std::size_t pos = 13;
        while (pos <= line.size()) {
            const std::size_t comma = line.find(',', pos);
            const std::string piece = line.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
            if (!piece.empty()) {
                try {
                    const double us = std::stod(piece);
                    if (us > 0.0) out.push_back(us / 1000.0);
                } catch (...) {
                    // Ignore malformed trailing values.
                }
            }
            if (comma == std::string::npos) break;
            pos = comma + 1;
        }
        break;
    }
    return out;
}

bool SaveBenchmarkHistory(
    const std::filesystem::path& data_root,
    const std::filesystem::path& out_dir,
    const std::string& timestamp_compact,
    std::filesystem::path& saved_dir_out,
    std::string& error_out) {
    error_out.clear();
    std::error_code ec;
    const std::filesystem::path root = data_root / "benchmarks";
    std::filesystem::create_directories(root, ec);
    if (ec) {
        error_out = "Could not create benchmark history folder: " + ec.message();
        return false;
    }
    std::string stamp = timestamp_compact.empty() ? "run" : timestamp_compact;
    std::filesystem::path dest = root / stamp;
    int suffix = 1;
    while (std::filesystem::exists(dest, ec)) {
        dest = root / (stamp + "-" + std::to_string(suffix++));
    }
    std::filesystem::create_directories(dest, ec);
    if (ec) {
        error_out = "Could not create benchmark history folder: " + ec.message();
        return false;
    }
    std::size_t copied = 0;
    for (const auto& ent : std::filesystem::directory_iterator(out_dir, ec)) {
        if (ec) break;
        std::error_code fec;
        if (!ent.is_regular_file(fec) || fec) continue;
        const std::string name = ent.path().filename().string();
        const std::string ext = ent.path().extension().string();
        if (name == "benchmark.json" || name == "benchmark.csv" || ext == ".bench" ||
            ext == ".start" || ext == ".log") {
            std::error_code cec;
            std::filesystem::copy_file(ent.path(), dest / name,
                                       std::filesystem::copy_options::overwrite_existing, cec);
            if (!cec) ++copied;
        }
    }
    if (copied == 0) {
        error_out = "No benchmark output files were found to save.";
        return false;
    }
    saved_dir_out = dest;
    return true;
}

std::vector<BenchmarkHistoryEntry> ListBenchmarkHistory(const std::filesystem::path& data_root) {
    std::vector<BenchmarkHistoryEntry> out;
    const std::filesystem::path root = data_root / "benchmarks";
    std::error_code ec;
    if (!std::filesystem::exists(root, ec) || !std::filesystem::is_directory(root, ec)) return out;
    for (const auto& ent : std::filesystem::directory_iterator(root, ec)) {
        if (ec) break;
        std::error_code fec;
        if (!ent.is_directory(fec) || fec) continue;
        const std::filesystem::path jpath = ent.path() / "benchmark.json";
        if (!std::filesystem::exists(jpath, fec)) continue;
        BenchmarkReport rep;
        if (!LoadBenchmarkReport(jpath, rep)) continue;
        BenchmarkHistoryEntry he;
        he.folder = ent.path().filename().string();
        he.timestamp = he.folder;
        he.gpu = rep.gpu;
        he.runs = static_cast<int>(rep.runs.size());
        for (const auto& run : rep.runs) {
            if (run.valid) ++he.valid_runs;
            if (run.score >= he.best_score) {
                he.best_score = run.score;
                he.best_label = run.label + " r" + std::to_string(run.round);
            }
        }
        he.best_fps = rep.best_fps;
        out.push_back(std::move(he));
    }
    std::sort(out.begin(), out.end(), [](const BenchmarkHistoryEntry& a, const BenchmarkHistoryEntry& b) {
        return a.folder > b.folder;
    });
    return out;
}

}  // namespace lilith
