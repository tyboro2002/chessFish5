// ChessFishTrainer (NNUE phase 4e/4f): trains the network on the data from ChessFishDatagen.
//
//   ChessFishTrainer [options] [files or folders ...]
//     files / folders   data files ("<fen> | <score> | <result>"); a folder means all its .txt files.
//                       Default: all .txt files in nnue/data/.
//     --name NAME       name of the saved nets (default "net"): nnue/nets/NAME-e<epoch>.nnue
//     --epochs N        passes over all training positions (default 20)
//     --batch N         positions per Adam step (default 16384)
//     --lr X            learning rate at the start (default 0.001)
//     --lr-drop X       the learning rate is multiplied by X ...     (default 0.5)
//     --lr-step N       ... every N epochs                           (default 5)
//     --lambda X        weight of the game result in the target      (default 0.25)
//     --threads N       threads for the forward/backward passes      (default: all cores)
//     --limit N         use only the first N positions after shuffling (quick tests)
//     --seed N          seed for the random start, the shuffle and the validation split (default 1)
//
// Every epoch: shuffle the training positions, go through them in batches (Backward for every position, then one
// AdamStep), then measure the loss on the validation positions (1%, never trained on) and save the network.
// The validation loss is the honest number: if the training loss keeps dropping but the validation loss doesn't,
// the network is memorising positions instead of learning chess.
//
// Every run also writes nnue/trainer/results/<name>.csv: the settings (lines starting with '#'), then one row for the
// start, one for every progress line and one for every finished epoch. Open nnue/trainer/viewer.html and add that
// folder to see the losses, learning rate and speed as charts, and to compare runs.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include "Adam.h"
#include "Dataset.h"

#ifndef TRAINER_DATA_DIR
#define TRAINER_DATA_DIR "nnue/data"
#endif
#ifndef TRAINER_NETS_DIR
#define TRAINER_NETS_DIR "nnue/nets"
#endif
#ifndef TRAINER_RESULTS_DIR
#define TRAINER_RESULTS_DIR "nnue/trainer/results"
#endif

namespace {

    struct Options {
        std::string name = "net";
        int epochs = 20;
        int batch = 16384;
        float lr = nnue::ADAM_DEFAULT_LR;
        float lrDrop = 0.5f;
        int lrStep = 5;
        float lambda = nnue::DEFAULT_LAMBDA;
        int threads = (int)std::max(1u, std::thread::hardware_concurrency());
        long long limit = 0;              // 0 = no limit
        uint32_t seed = 1;
        std::vector<std::string> inputs;  // files or folders
    };

    void Usage() {
        std::cerr << "usage: ChessFishTrainer [--name NAME] [--epochs N] [--batch N] [--lr X] [--lr-drop X] [--lr-step N]\n"
                     "                        [--lambda X] [--threads N] [--limit N] [--seed N] [files or folders ...]\n";
    }

    // Reads the command line into `opt`; false on anything it doesn't understand.
    bool ParseArgs(int argc, char **argv, Options &opt) {
        for (int i = 1; i < argc; ++i) {
            const std::string a = argv[i];
            if (a.rfind("--", 0) != 0) { opt.inputs.push_back(a); continue; }
            if (i + 1 >= argc) return false;
            const std::string v = argv[++i];
            try {
                if (a == "--name") opt.name = v;
                else if (a == "--epochs") opt.epochs = std::stoi(v);
                else if (a == "--batch") opt.batch = std::stoi(v);
                else if (a == "--lr") opt.lr = std::stof(v);
                else if (a == "--lr-drop") opt.lrDrop = std::stof(v);
                else if (a == "--lr-step") opt.lrStep = std::stoi(v);
                else if (a == "--lambda") opt.lambda = std::stof(v);
                else if (a == "--threads") opt.threads = std::stoi(v);
                else if (a == "--limit") opt.limit = std::stoll(v);
                else if (a == "--seed") opt.seed = (uint32_t)std::stoul(v);
                else return false;
            } catch (const std::exception &) {
                return false;
            }
        }
        return opt.epochs > 0 && opt.batch > 0 && opt.lr > 0 && opt.lrStep > 0 && opt.threads > 0 &&
               opt.lambda >= 0 && opt.lambda <= 1 && opt.limit >= 0;
    }

    // Files and folders -> a sorted list of files (a folder gives all its .txt files).
    std::vector<std::string> DataFiles(const std::vector<std::string> &inputs) {
        namespace fs = std::filesystem;
        std::vector<std::string> files;
        for (const std::string &in : inputs) {
            std::error_code ec;
            if (fs::is_directory(in, ec)) {
                for (const auto &e : fs::directory_iterator(in, ec))
                    if (e.is_regular_file() && e.path().extension() == ".txt") files.push_back(e.path().string());
            } else {
                files.push_back(in);
            }
        }
        std::sort(files.begin(), files.end());
        return files;
    }

    // Runs work(t, begin, end) on `threads` threads, each with its own part of [0, n).
    template <class F>
    void Parallel(int threads, std::size_t n, F work) {
        std::vector<std::thread> pool;
        const std::size_t chunk = (n + threads - 1) / threads;
        for (int t = 0; t < threads; ++t) {
            const std::size_t begin = std::min(n, t * chunk), end = std::min(n, begin + chunk);
            if (begin < end) pool.emplace_back(work, t, begin, end);
        }
        for (std::thread &th : pool) th.join();
    }

    // Average loss over a set of positions, without training (forward only).
    double AverageLoss(const nnue::Network &net, const std::vector<nnue::PackedPos> &set, float lambda, int threads) {
        if (set.empty()) return 0.0;
        std::vector<double> sums(threads, 0.0);
        Parallel(threads, set.size(), [&](int t, std::size_t begin, std::size_t end) {
            double sum = 0.0;
            for (std::size_t i = begin; i < end; ++i) {
                const nnue::TrainingPos p = nnue::Unpack(set[i]);
                sum += nnue::Loss(nnue::Prediction(nnue::Forward(net, p.st)), nnue::Target(p, lambda));
            }
            sums[t] = sum;
        });
        double total = 0.0;
        for (double s : sums) total += s;
        return total / (double)set.size();
    }

    // The run's log for the viewer: one CSV row per event, written at once (a stopped run keeps what it has).
    //   kind,epoch,positions,train_loss,validation_loss,lr,seconds,pos_per_s
    //   kind = start (before training), progress (the 10-second lines), epoch (an epoch finished)
    //   positions = positions done in this epoch; seconds = time since this epoch started
    struct Log {
        std::ofstream out;
        void Row(const char *kind, int epoch, std::size_t positions, double train, double validation, float lr,
                 double seconds, double perSecond) {
            if (!out) return;
            auto number = [](double x) {               // empty when not measured; 8 digits (losses are ~0.007)
                if (x < 0) return std::string();
                char b[32];
                std::snprintf(b, sizeof b, "%.8g", x);
                return std::string(b);
            };
            char buf[256];
            std::snprintf(buf, sizeof buf, "%s,%d,%zu,%s,%s,%g,%.1f,%.0f\n", kind, epoch, positions,
                          number(train).c_str(), number(validation).c_str(), lr, seconds, perSecond);
            out << buf << std::flush;
        }
    };

    std::string Now() {   // e.g. "2026-12-29 14:42:05", local time
        const std::time_t t = std::time(nullptr);
        char buf[32];
        std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M:%S", std::localtime(&t));
        return buf;
    }

    std::string Duration(double seconds) {   // e.g. "1h 05m", "4m 10s", "12s"
        const long long s = (long long)seconds;
        char buf[32];
        if (s >= 3600) std::snprintf(buf, sizeof buf, "%lldh %02lldm", s / 3600, (s / 60) % 60);
        else if (s >= 60) std::snprintf(buf, sizeof buf, "%lldm %02llds", s / 60, s % 60);
        else std::snprintf(buf, sizeof buf, "%llds", s);
        return buf;
    }

} // namespace

int main(int argc, char **argv) {
    Options opt;
    if (!ParseArgs(argc, argv, opt)) { Usage(); return 2; }
    if (opt.inputs.empty()) opt.inputs.push_back(TRAINER_DATA_DIR);
    const std::vector<std::string> files = DataFiles(opt.inputs);
    if (files.empty()) { std::cerr << "no data files found\n"; return 1; }

    // ---- data ----
    using clock = std::chrono::steady_clock;
    auto t0 = clock::now();
    const std::string started = Now();
    std::cout << "loading " << files.size() << " file(s) ..." << std::endl;
    nnue::Dataset data;
    long long badLines = 0;
    if (!nnue::LoadDataset(files, 0.01, opt.seed, data, badLines)) { std::cerr << "cannot read the data files\n"; return 1; }
    if (opt.limit > 0 && (std::size_t)opt.limit < data.train.size()) data.train.resize((std::size_t)opt.limit);
    if (data.train.empty()) { std::cerr << "no training positions\n"; return 1; }
    std::cout << "  " << data.train.size() << " training + " << data.validation.size() << " validation positions"
              << (badLines ? ", " + std::to_string(badLines) + " bad lines skipped" : std::string())
              << " (" << Duration(std::chrono::duration<double>(clock::now() - t0).count()) << ")\n";

    // ---- network and optimizer ----
    auto net = std::make_unique<nnue::Network>();
    auto adam = std::make_unique<nnue::Adam>();
    nnue::InitRandom(*net, opt.seed);
    nnue::Clear(*adam);
    std::vector<std::unique_ptr<nnue::Gradients>> grads;   // one per thread, added together after each batch
    for (int t = 0; t < opt.threads; ++t) grads.push_back(std::make_unique<nnue::Gradients>());
    static_assert(sizeof(nnue::Gradients) % sizeof(float) == 0, "Gradients must be only floats");
    const std::size_t floatsPerGrads = sizeof(nnue::Gradients) / sizeof(float);

    std::error_code ec;
    std::filesystem::create_directories(TRAINER_NETS_DIR, ec);
    std::filesystem::create_directories(TRAINER_RESULTS_DIR, ec);
    const std::string logFile = std::string(TRAINER_RESULTS_DIR) + "/" + opt.name + ".csv";
    Log log;
    log.out.open(logFile, std::ios::binary);   // a new run with the same name replaces the old log (like its nets)
    if (log.out) {
        log.out << "# ChessFishTrainer run\n# name," << opt.name << "\n# started," << started
                << "\n# epochs," << opt.epochs << "\n# batch," << opt.batch << "\n# lr," << opt.lr
                << "\n# lr_drop," << opt.lrDrop << "\n# lr_step," << opt.lrStep << "\n# lambda," << opt.lambda
                << "\n# threads," << opt.threads << "\n# seed," << opt.seed << "\n# hidden," << nnue::H
                << "\n# train_positions," << data.train.size() << "\n# validation_positions," << data.validation.size()
                << "\n# bad_lines," << badLines << "\n# files," << files.size() << "\n";
        for (const std::string &f : files) log.out << "# file," << f << "\n";
        log.out << "kind,epoch,positions,train_loss,validation_loss,lr,seconds,pos_per_s\n" << std::flush;
    } else {
        std::cerr << "warning: cannot write the log " << logFile << " (training goes on)\n";
    }

    const double startValidation = AverageLoss(*net, data.validation, opt.lambda, opt.threads);
    log.Row("start", 0, 0, -1, startValidation, opt.lr, 0, 0);
    std::cout << "training: " << opt.epochs << " epochs, batch " << opt.batch << ", lr " << opt.lr << " (x" << opt.lrDrop
              << " every " << opt.lrStep << " epochs), lambda " << opt.lambda << ", " << opt.threads << " threads\n"
              << "  log: " << logFile << "\n"
              << "  start: validation loss " << startValidation << std::endl;

    std::mt19937 rng(opt.seed);
    double bestValidation = 1e9;
    int bestEpoch = 0;
    for (int epoch = 1; epoch <= opt.epochs; ++epoch) {
        const float lr = opt.lr * std::pow(opt.lrDrop, (float)((epoch - 1) / opt.lrStep));
        std::shuffle(data.train.begin(), data.train.end(), rng);   // a new order every epoch
        const auto epochStart = clock::now();
        auto lastReport = epochStart;
        double lossSum = 0.0;
        std::size_t done = 0;

        for (std::size_t begin = 0; begin < data.train.size(); begin += (std::size_t)opt.batch) {
            const std::size_t end = std::min(data.train.size(), begin + (std::size_t)opt.batch);
            std::vector<double> losses(opt.threads, 0.0);

            // Every thread: Backward for its part of the batch, into its own gradients.
            Parallel(opt.threads, end - begin, [&](int t, std::size_t from, std::size_t to) {
                nnue::Clear(*grads[t]);
                double sum = 0.0;
                for (std::size_t i = begin + from; i < begin + to; ++i)
                    sum += nnue::Backward(*net, nnue::Unpack(data.train[i]), opt.lambda, *grads[t]);
                losses[t] = sum;
            });
            // Add the other threads' gradients to thread 0's (threads that got no work have all zeros).
            const std::size_t used = std::min<std::size_t>((std::size_t)opt.threads, end - begin);
            float *total = reinterpret_cast<float *>(grads[0].get());
            for (std::size_t t = 1; t < used; ++t) {
                const float *part = reinterpret_cast<const float *>(grads[t].get());
                for (std::size_t k = 0; k < floatsPerGrads; ++k) total[k] += part[k];
            }
            nnue::AdamStep(*net, *grads[0], (int)(end - begin), *adam, lr);

            for (double l : losses) lossSum += l;
            done = end;
            const auto now = clock::now();
            if (now - lastReport >= std::chrono::seconds(10)) {
                lastReport = now;
                const double secs = std::chrono::duration<double>(now - epochStart).count();
                log.Row("progress", epoch, done, lossSum / done, -1, lr, secs, done / secs);
                std::cout << "  epoch " << epoch << ": " << done << "/" << data.train.size() << "  loss "
                          << lossSum / done << "  " << (long long)(done / secs) << " pos/s  left about "
                          << Duration(secs / done * (data.train.size() - done)) << std::endl;
            }
        }

        const double validation = AverageLoss(*net, data.validation, opt.lambda, opt.threads);
        const double epochSecs = std::chrono::duration<double>(clock::now() - epochStart).count();
        log.Row("epoch", epoch, done, lossSum / done, validation, lr, epochSecs, done / epochSecs);
        const std::string file = std::string(TRAINER_NETS_DIR) + "/" + opt.name + "-e" + std::to_string(epoch) + ".nnue";
        const bool saved = nnue::Save(*net, file);
        if (validation < bestValidation) { bestValidation = validation; bestEpoch = epoch; }
        std::cout << "epoch " << epoch << " done (" << Duration(std::chrono::duration<double>(clock::now() - epochStart).count())
                  << ", lr " << lr << "): training loss " << lossSum / done << ", validation loss " << validation
                  << (saved ? ", saved " + file : ", SAVING FAILED: " + file) << std::endl;
    }
    std::cout << "done: best validation loss " << bestValidation << " after epoch " << bestEpoch
              << " (" << TRAINER_NETS_DIR << "/" << opt.name << "-e" << bestEpoch << ".nnue)\n";
    return 0;
}
