// Evolution of the alphas of AlphaCAMM inside the runs (../DataChain.sh): each run (Dataset_Run<N>.root of
// DataSet.yaml) split in blocks of consecutive events (5000 by default). A block never takes events of two
// runs: the last events of a run join the block before them when they are less than half a block. For each
// block, the alphas (the cuts of ../plots/Plots.yaml, as DataChainSummary.C) of each direction: their rate
// and their energy, length and angle. All the runs in the same plots, one after the other (the block on the
// X axis, labelled with its run, the runs separated by dashed lines). A table of the blocks and
// AlphaEvolution.pdf with
//   1. the rate of the alphas and their mean energy, length and angle in each block, each direction (the
//      errors: statistical, of the counts and of the means);
//   2. a page per direction: the energy, the length and the angle against the block, each block normalized
//      to 1 (the shape of the distributions, whatever the number of alphas).
// Launched in the folder of the datasets (<output dir>/datasets of DataChain.sh), with the runs (numbers
// separated by spaces; empty: all those of the folder) and the events per block:
//   restRoot -l -b -q -e '.x <AlphaCAMM>/analysis/datasets/AlphaEvolution.C+(".", "70 71 72 73 74", 5000)'
// The events of a run are taken in the order of its dataset (its files in order, each in time order). The
// rate of a block is over the time between its first and last events.

#include <ROOT/RDataFrame.hxx>
#include <TAxis.h>
#include <TCanvas.h>
#include <TGraphErrors.h>
#include <TH1D.h>
#include <TH2D.h>
#include <TLegend.h>
#include <TLine.h>
#include <TList.h>
#include <TMath.h>
#include <TPad.h>
#include <TRestDataSet.h>
#include <TStyle.h>
#include <TSystemDirectory.h>
#include <TSystemFile.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

// The alphas (../plots/Plots.yaml: fiducial), as DataChainSummary.C
constexpr double kFiducialRadius = 100;  // mm
constexpr double kMinEnergy = 1000;      // ADC
const std::array<const char*, 2> kDirections = {"Downwards", "Upwards"};
const std::array<int, 2> kDirectionColors = {kBlue + 1, kRed + 1};
// The observables: name, axis title, bins and range (as DataChainSummary.C)
struct Observable {
    const char* name;
    const char* title;
    int bins;
    double min, max;
};
const std::array<Observable, 3> kObservables = {{{"Energy", "Energy (ADC)", 100, 0, 1e6},
                                                 {"Length", "Length (mm)", 100, 0, 100},
                                                 {"Angle", "Angle (rad)", 50, 0, TMath::Pi()}}};

std::string Alphas() {
    return "tckLineAna_OriginX * tckLineAna_OriginX + tckLineAna_OriginY * tckLineAna_OriginY < " +
           std::to_string(kFiducialRadius * kFiducialRadius) + " && tckLineAna_Energy > " +
           std::to_string(kMinEnergy);
}

std::string Date(double unixSeconds) {
    const std::time_t t = static_cast<std::time_t>(unixSeconds);
    char text[32];
    std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M", std::gmtime(&t));
    return text;
}

// A block of consecutive events of a run, and its alphas of each direction (energy, length and angle)
struct Block {
    int run = 0;
    long long events = 0;
    double start = 0, end = 0;
    std::array<std::array<std::vector<double>, 3>, 2> alphas;
    double Hours() const { return (end - start) / 3600; }
};

// The runs of the folder: the numbers <N> of Dataset_Run<N>.root, in order
std::vector<int> FindRuns(const std::string& directory) {
    const std::string prefix = "Dataset_Run", suffix = ".root";
    std::vector<int> numbers;
    TSystemDirectory folder("datasets", directory.c_str());
    std::unique_ptr<TList> files(folder.GetListOfFiles());
    if (!files) return numbers;
    for (auto object : *files) {
        const std::string file = object->GetName();
        if (file.size() <= prefix.size() + suffix.size() || file.rfind(prefix, 0) != 0) continue;
        if (file.compare(file.size() - suffix.size(), suffix.size(), suffix) != 0) continue;
        const std::string number = file.substr(prefix.size(), file.size() - prefix.size() - suffix.size());
        if (number.empty() || number.find_first_not_of("0123456789") != std::string::npos) continue;
        numbers.push_back(std::stoi(number));
    }
    std::sort(numbers.begin(), numbers.end());
    return numbers;
}

// The blocks of a run, added to blocks
void ReadBlocks(const std::string& fileName, int number, long long blockEvents, std::vector<Block>& blocks) {
    TRestDataSet dataSet(fileName);
    auto frame = dataSet.GetDataFrame()
                     .Define("time", "double(timeSeconds)")
                     .Define("alpha", "int(" + Alphas() + ")")
                     .Define("direction", "int(tckLineAna_Downwards > 0) - int(tckLineAna_Downwards < 0)")
                     .Define("energy", "double(tckLineAna_Energy)")
                     .Define("length", "double(tckLineAna_Length)")
                     .Define("angle", "double(tckLineAna_Angle)");
    // In the order of the dataset (no implicit multithreading)
    auto time = frame.Take<double>("time");
    auto alpha = frame.Take<int>("alpha");
    auto direction = frame.Take<int>("direction");
    const std::array<ROOT::RDF::RResultPtr<std::vector<double>>, 3> values = {
        frame.Take<double>("energy"), frame.Take<double>("length"), frame.Take<double>("angle")};
    const long long events = static_cast<long long>(time->size());
    if (events == 0) {
        std::printf("Run %d: no events, skipped\n", number);
        return;
    }
    // The last events join the block before them when they are less than half a block
    long long nBlocks = events / blockEvents;
    if (nBlocks == 0 || events % blockEvents >= (blockEvents + 1) / 2) nBlocks++;
    const size_t first = blocks.size();
    blocks.resize(first + nBlocks);
    for (long long i = 0; i < events; i++) {
        Block& block = blocks[first + std::min(i / blockEvents, nBlocks - 1)];
        const double t = (*time)[i];
        if (block.events == 0 || t < block.start) block.start = t;
        if (block.events == 0 || t > block.end) block.end = t;
        block.events++;
        block.run = number;
        const int d = (*direction)[i];
        if ((*alpha)[i] == 0 || d == 0) continue;
        for (size_t k = 0; k < values.size(); k++) block.alphas[d > 0 ? 0 : 1][k].push_back((*values[k])[i]);
    }
}

// The mean of some values and its statistical error (RMS / sqrt(N))
std::pair<double, double> Mean(const std::vector<double>& values) {
    if (values.empty()) return {0, 0};
    double sum = 0, sum2 = 0;
    for (double v : values) {
        sum += v;
        sum2 += v * v;
    }
    const double n = values.size(), mean = sum / n;
    return {mean, std::sqrt(std::max(0., sum2 / n - mean * mean) / n)};
}

// The rate of the alphas of a direction in a block (per hour) and its statistical error
std::pair<double, double> Rate(const Block& block, size_t d) {
    const double hours = block.Hours(), n = block.alphas[d][0].size();
    if (hours <= 0) return {0, 0};
    return {n / hours, std::sqrt(n) / hours};
}

// The X axis of the blocks: the label of each run at its middle block
void LabelRuns(TAxis& axis, const std::vector<Block>& blocks) {
    for (size_t b = 0; b < blocks.size();) {
        size_t end = b;
        while (end < blocks.size() && blocks[end].run == blocks[b].run) end++;
        axis.SetBinLabel((b + end) / 2 + 1, Form("Run %d", blocks[b].run));
        b = end;
    }
    axis.LabelsOption("h");
}

// Dashed lines between the runs, from y0 to y1 on the current pad, kept in keep
void DrawSeparators(const std::vector<Block>& blocks, double y0, double y1,
                    std::vector<std::unique_ptr<TObject>>& keep) {
    for (size_t b = 1; b < blocks.size(); b++) {
        if (blocks[b].run == blocks[b - 1].run) continue;
        auto line = std::make_unique<TLine>(b + 0.5, y0, b + 0.5, y1);
        line->SetLineStyle(2);
        line->SetLineColor(kGray + 2);
        line->Draw();
        keep.push_back(std::move(line));
    }
}

}  // namespace

void AlphaEvolution(const std::string& directory = ".", const std::string& runList = "",
                    long long blockEvents = 5000, const std::string& outputFileName = "AlphaEvolution.pdf") {
    gStyle->SetOptStat(0);
    gStyle->SetPalette(kBird);
    if (blockEvents <= 0) {
        std::printf("The events per block must be positive\n");
        return;
    }
    auto numbers = FindRuns(directory);
    // Only the runs of the list (numbers separated by spaces), if any
    std::vector<int> selected;
    std::istringstream list(runList);
    for (int number; list >> number;) selected.push_back(number);
    if (!selected.empty()) {
        numbers.erase(std::remove_if(numbers.begin(), numbers.end(),
                                     [&selected](int n) {
                                         return std::find(selected.begin(), selected.end(), n) ==
                                                selected.end();
                                     }),
                      numbers.end());
    }
    std::vector<Block> blocks;
    for (int number : numbers) {
        const std::string fileName = directory + "/Dataset_Run" + std::to_string(number) + ".root";
        ReadBlocks(fileName, number, blockEvents, blocks);
    }
    if (blocks.empty()) {
        std::printf("No events of Dataset_Run<N>.root of the runs in %s\n", directory.c_str());
        return;
    }
    const int nBlocks = static_cast<int>(blocks.size());

    // Table
    std::printf("\nBlocks of %lld events (a run never mixed with another). Alphas: origin in r < %.0f mm,\n"
                "energy > %.0f ADC (../plots/Plots.yaml); rates per hour with their statistical error, mean\n"
                "energy (ADC), length (mm) and angle (rad).\n\n",
                blockEvents, kFiducialRadius, kMinEnergy);
    std::printf("%5s %5s %7s  %-16s %6s", "Run", "Block", "Events", "Start (UTC)", "Hours");
    for (const char* name : kDirections) {
        std::printf("  %-9s %6s %-16s %8s %6s %6s", name, "N", "rate/h", "<E>", "<L>", "<ang>");
    }
    std::printf("\n");
    for (int b = 0; b < nBlocks; b++) {
        const Block& block = blocks[b];
        std::printf("%5d %5d %7lld  %-16s %6.2f", block.run, b + 1, block.events, Date(block.start).c_str(),
                    block.Hours());
        for (size_t d = 0; d < kDirections.size(); d++) {
            const auto rate = Rate(block, d);
            std::printf("  %-9s %6zu %-16s %8.3g %6.3g %6.3g", "", block.alphas[d][0].size(),
                        Form("%.3g +- %.2g", rate.first, rate.second), Mean(block.alphas[d][0]).first,
                        Mean(block.alphas[d][1]).first, Mean(block.alphas[d][2]).first);
        }
        std::printf("\n");
    }

    TCanvas canvas("canvas", "", 1600, 1000);
    const std::string pdf = outputFileName;
    canvas.Print((pdf + "[").c_str());
    std::vector<std::unique_ptr<TObject>> keep;
    const std::string blockTitle = Form("Block (%lld events)", blockEvents);

    // 1. The rate and the mean energy, length and angle of each block, each direction
    canvas.Divide(2, 2);
    for (size_t k = 0; k < 1 + kObservables.size(); k++) {
        canvas.cd(k + 1);
        gPad->SetGrid();
        std::array<std::unique_ptr<TGraphErrors>, 2> graphs;
        double minimum = 0, maximum = 0;
        bool any = false;
        for (size_t d = 0; d < kDirections.size(); d++) {
            graphs[d] = std::make_unique<TGraphErrors>();
            for (int b = 0; b < nBlocks; b++) {
                const auto point = k == 0 ? Rate(blocks[b], d) : Mean(blocks[b].alphas[d][k - 1]);
                if (blocks[b].alphas[d][0].empty() && k > 0) continue;
                const int n = graphs[d]->GetN();
                graphs[d]->SetPoint(n, b + 1 + (d == 0 ? -0.1 : 0.1), point.first);
                graphs[d]->SetPointError(n, 0, point.second);
                if (!any || point.first - point.second < minimum) minimum = point.first - point.second;
                if (!any || point.first + point.second > maximum) maximum = point.first + point.second;
                any = true;
            }
            graphs[d]->SetMarkerStyle(20 + d);
            graphs[d]->SetMarkerSize(0.6);
            graphs[d]->SetMarkerColor(kDirectionColors[d]);
            graphs[d]->SetLineColor(kDirectionColors[d]);
        }
        const std::string yTitle =
            k == 0 ? "Alphas per hour" : std::string("Mean ") + kObservables[k - 1].title;
        const std::string title =
            k == 0 ? "Rate of the alphas" : std::string("Mean ") + kObservables[k - 1].name;
        auto frame = std::make_unique<TH1D>(Form("frame%zu", k), (title + ";;" + yTitle).c_str(), nBlocks,
                                            0.5, nBlocks + 0.5);
        frame->SetDirectory(nullptr);
        LabelRuns(*frame->GetXaxis(), blocks);
        frame->GetXaxis()->SetTitle(blockTitle.c_str());
        const double margin = any && maximum > minimum ? 0.1 * (maximum - minimum) : 1;
        const double y0 = k == 0 ? 0 : minimum - margin, y1 = maximum + margin;
        frame->SetMinimum(y0);
        frame->SetMaximum(y1);
        frame->Draw("axis");
        DrawSeparators(blocks, y0, y1, keep);
        auto legend = std::make_unique<TLegend>(0.75, 0.8, 0.9, 0.9);
        for (size_t d = 0; d < kDirections.size(); d++) {
            if (graphs[d]->GetN() > 0) graphs[d]->Draw("P");
            legend->AddEntry(graphs[d].get(), kDirections[d], "lp");
        }
        legend->Draw();
        keep.push_back(std::move(frame));
        keep.push_back(std::move(legend));
        for (auto& g : graphs) keep.push_back(std::move(g));
    }
    canvas.Print(pdf.c_str());

    // 2. A page per direction: the distributions against the block, each block normalized to 1
    for (size_t d = 0; d < kDirections.size(); d++) {
        canvas.Clear();
        canvas.Divide(1, kObservables.size());
        for (size_t k = 0; k < kObservables.size(); k++) {
            const auto& observable = kObservables[k];
            canvas.cd(k + 1);
            gPad->SetRightMargin(0.08);
            const std::string title = std::string(kDirections[d]) + ": " + observable.name + " (each block" +
                                      " normalized to 1);" + blockTitle + ";" + observable.title +
                                      ";Fraction per bin";
            auto map = std::make_unique<TH2D>(Form("map%zu_%zu", d, k), title.c_str(), nBlocks, 0.5,
                                              nBlocks + 0.5, observable.bins, observable.min, observable.max);
            map->SetDirectory(nullptr);
            for (int b = 0; b < nBlocks; b++) {
                for (double v : blocks[b].alphas[d][k]) map->Fill(b + 1, v);
                double sum = 0;
                for (int y = 1; y <= observable.bins; y++) sum += map->GetBinContent(b + 1, y);
                if (sum <= 0) continue;
                for (int y = 1; y <= observable.bins; y++) {
                    map->SetBinContent(b + 1, y, map->GetBinContent(b + 1, y) / sum);
                }
            }
            map->SetEntries(nBlocks);
            LabelRuns(*map->GetXaxis(), blocks);
            map->GetXaxis()->SetTitle(blockTitle.c_str());
            map->GetXaxis()->SetTitleSize(0.06);
            map->GetXaxis()->SetLabelSize(0.06);
            map->GetYaxis()->SetTitleSize(0.06);
            map->GetYaxis()->SetTitleOffset(0.6);
            map->Draw("colz");
            DrawSeparators(blocks, observable.min, observable.max, keep);
            keep.push_back(std::move(map));
        }
        canvas.Print(pdf.c_str());
    }
    canvas.Print((pdf + "]").c_str());
    std::printf("\n%s written\n", pdf.c_str());
}
