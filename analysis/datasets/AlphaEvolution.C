// Rate of the alphas of AlphaCAMM against time (../DataChain.sh): each run (Dataset_Run<N>.root of
// DataSet.yaml) split in blocks of consecutive events (5000 by default). A block never takes events of two
// runs: the last events of a run join the block before them when they are less than half a block. The
// alphas are the tracks of the line analysis with the origin inside the fiducial radius and the energy over
// the minimum (arguments; by default those of ../plots/Plots.yaml, 100 mm and 1000 ADC): all of them (All,
// as the rate of Plots.yaml, the unknown direction included) and split by their direction along the drift
// axis (tckLineAna_Downwards: downwards, e.g. from the cathode, or upwards, e.g. from the readout). A table
// of the blocks and AlphaEvolution.pdf: the rate of all the alphas and of each direction against time, all
// the runs (their numbers on the upper axis), a point per block (its time span; the rate in alphas per cm2
// per second, over the fiducial area pi r^2), the periods without data shaded ("No data": between the runs,
// and inside a run two consecutive events further apart than the maximum gap, an argument, 30 minutes by
// default; not counted in the time of the blocks), the rate axis linear or logarithmic (an argument). The
// spectra, lengths, angles... of the blocks: ../plots/PlotBlocks.sh (Plots.yaml of each block).
// Launched in the folder of the datasets (<output dir>/datasets of DataChain.sh), with the runs (numbers
// separated by spaces; empty: all those of the folder), the events per block, the fiducial radius (mm), the
// minimum energy (ADC), the maximum gap (minutes), the output file and the logarithmic rate axis
// (true/false):
//   restRoot -l -b -q -e \
//       '.x <AlphaCAMM>/analysis/datasets/AlphaEvolution.C+(".", "70 71 72 73 74", 5000, 100, 1000, 30)'
//   macro=<AlphaCAMM>/analysis/datasets/AlphaEvolution.C
//   restRoot -l -b -q -e ".x $macro+(\".\", \"\", 5000, 100, 1000, 30, \"AlphaEvolution_log.pdf\", true)"
// The events of a run are taken in the order of its dataset (its files in order, each in time order).

#include <ROOT/RDataFrame.hxx>
#include <TAxis.h>
#include <TBox.h>
#include <TCanvas.h>
#include <TGraphErrors.h>
#include <TH1D.h>
#include <TLatex.h>
#include <TLegend.h>
#include <TLine.h>
#include <TList.h>
#include <TMath.h>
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

// The alphas of each direction, then all of them (the unknown direction included)
const std::array<const char*, 3> kSeries = {"Downwards", "Upwards", "All"};
const std::array<int, 3> kSeriesColors = {kBlue + 1, kRed + 1, kBlack};
const size_t kAll = 2;

std::string Date(double unixSeconds) {
    const std::time_t t = static_cast<std::time_t>(unixSeconds);
    char text[32];
    std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M", std::gmtime(&t));
    return text;
}

// A block of consecutive events of a run, and the energy, length and angle of its alphas of each series
struct Block {
    int run = 0, index = 0;  // index: the block in its run, from 1
    long long events = 0;
    double start = 0, end = 0, seconds = 0;  // seconds: end - start without the gaps inside
    std::array<std::array<std::vector<double>, 3>, kSeries.size()> alphas;
    double Hours() const { return seconds / 3600; }
};

// A run: its time and its periods without data (gaps between two events)
struct Run {
    int number = 0;
    double start = 0, end = 0;
    std::vector<std::pair<double, double>> gaps;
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

// A run: its blocks added to blocks; false if it has no events
bool ReadRun(const std::string& fileName, int number, long long blockEvents, double radius, double minEnergy,
             double maxGap, std::vector<Block>& blocks, Run& run) {
    TRestDataSet dataSet(fileName);
    auto frame = dataSet.GetDataFrame()
                     .Define("time", "double(timeSeconds)")
                     .Define("direction", "int(tckLineAna_Downwards > 0) - int(tckLineAna_Downwards < 0)")
                     .Define("x", "double(tckLineAna_OriginX)")
                     .Define("y", "double(tckLineAna_OriginY)")
                     .Define("energy", "double(tckLineAna_Energy)")
                     .Define("length", "double(tckLineAna_Length)")
                     .Define("angle", "double(tckLineAna_Angle)");
    // In the order of the dataset (no implicit multithreading); RResultPtr::operator* is not const
    auto time = frame.Take<double>("time");
    auto direction = frame.Take<int>("direction");
    auto x = frame.Take<double>("x");
    auto y = frame.Take<double>("y");
    std::array<ROOT::RDF::RResultPtr<std::vector<double>>, 3> values = {
        frame.Take<double>("energy"), frame.Take<double>("length"), frame.Take<double>("angle")};
    const long long events = static_cast<long long>(time->size());
    if (events == 0) {
        std::printf("Run %d: no events, skipped\n", number);
        return false;
    }
    // The periods without data: two consecutive events (in time) further apart than maxGap
    std::vector<double> sorted(time->begin(), time->end());
    std::sort(sorted.begin(), sorted.end());
    run = Run();
    run.number = number;
    run.start = sorted.front();
    run.end = sorted.back();
    for (size_t i = 1; i < sorted.size(); i++) {
        if (sorted[i] - sorted[i - 1] > maxGap) run.gaps.emplace_back(sorted[i - 1], sorted[i]);
    }
    // The last events join the block before them when they are less than half a block
    long long nBlocks = events / blockEvents;
    if (nBlocks == 0 || events % blockEvents >= (blockEvents + 1) / 2) nBlocks++;
    const size_t first = blocks.size();
    blocks.resize(first + nBlocks);
    for (long long i = 0; i < events; i++) {
        const long long b = std::min(i / blockEvents, nBlocks - 1);
        Block& block = blocks[first + b];
        const double t = (*time)[i];
        if (block.events == 0 || t < block.start) block.start = t;
        if (block.events == 0 || t > block.end) block.end = t;
        block.events++;
        block.run = number;
        block.index = static_cast<int>(b) + 1;
        if ((*values[0])[i] <= minEnergy) continue;
        const double xi = (*x)[i], yi = (*y)[i];
        if (xi * xi + yi * yi >= radius * radius) continue;
        for (size_t k = 0; k < values.size(); k++) block.alphas[kAll][k].push_back((*values[k])[i]);
        if ((*direction)[i] == 0) continue;
        const int d = (*direction)[i] > 0 ? 0 : 1;
        for (size_t k = 0; k < values.size(); k++) block.alphas[d][k].push_back((*values[k])[i]);
    }
    // The time of each block without the gaps inside it
    for (size_t b = first; b < blocks.size(); b++) {
        Block& block = blocks[b];
        block.seconds = block.end - block.start;
        for (const auto& gap : run.gaps) {
            if (gap.first >= block.start && gap.second <= block.end) block.seconds -= gap.second - gap.first;
        }
    }
    return true;
}

// The mean of some values
double Mean(const std::vector<double>& values) {
    double sum = 0;
    for (double v : values) sum += v;
    return values.empty() ? 0 : sum / values.size();
}

// The rate of the alphas of a series in a block per unit area and time (alphas/cm2/s, area in cm2) and its
// statistical error
std::pair<double, double> Rate(const Block& block, size_t d, double area) {
    const double exposure = block.seconds * area, n = block.alphas[d][0].size();
    if (exposure <= 0) return {0, 0};
    return {n / exposure, std::sqrt(n) / exposure};
}

}  // namespace

void AlphaEvolution(const std::string& directory = ".", const std::string& runList = "",
                    long long blockEvents = 5000, double fiducialRadius = 100, double minEnergy = 1000,
                    double maxGapMinutes = 30, const std::string& outputFileName = "AlphaEvolution.pdf",
                    bool logScale = false) {
    gStyle->SetOptStat(0);
    if (blockEvents <= 0 || fiducialRadius <= 0 || maxGapMinutes <= 0) {
        std::printf("The events per block, the fiducial radius and the maximum gap must be positive\n");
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
    const double area = TMath::Pi() * fiducialRadius * fiducialRadius / 100;  // cm2, the fiducial circle
    std::vector<Block> blocks;
    std::vector<Run> runs;
    const double maxGap = 60 * maxGapMinutes;  // s
    for (int number : numbers) {
        const std::string fileName = directory + "/Dataset_Run" + std::to_string(number) + ".root";
        Run run;
        if (ReadRun(fileName, number, blockEvents, fiducialRadius, minEnergy, maxGap, blocks, run)) {
            runs.push_back(std::move(run));
        }
    }
    if (runs.empty()) {
        std::printf("No events of Dataset_Run<N>.root of the runs in %s\n", directory.c_str());
        return;
    }
    // The periods without data: inside the runs, and between the runs (in time order)
    std::sort(runs.begin(), runs.end(), [](const Run& a, const Run& b) { return a.start < b.start; });
    std::vector<std::pair<double, double>> gaps;
    double first = runs.front().start, last = runs.front().end;
    for (size_t i = 0; i < runs.size(); i++) {
        gaps.insert(gaps.end(), runs[i].gaps.begin(), runs[i].gaps.end());
        if (i > 0 && runs[i].start - last > maxGap) gaps.emplace_back(last, runs[i].start);
        first = std::min(first, runs[i].start);
        last = std::max(last, runs[i].end);
    }
    std::sort(gaps.begin(), gaps.end());

    // Table
    std::printf("\nBlocks of %lld events (a run never mixed with another). Alphas: origin in r < %g mm,\n"
                "energy > %g ADC. Hours: the time of the block without the gaps of more than %g minutes;\n"
                "rates in alphas/cm2/s (over the fiducial area, %.4g cm2) with their statistical error,\n"
                "mean energy (ADC), length (mm) and angle (rad). All: both directions and the unknown\n"
                "one.\n\n",
                blockEvents, fiducialRadius, minEnergy, maxGapMinutes, area);
    std::printf("%5s %5s %7s  %-16s %6s", "Run", "Block", "Events", "Start (UTC)", "Hours");
    for (const char* name : kSeries) {
        std::printf("  %-9s %6s %-20s %8s %6s %6s", name, "N", "alphas/cm2/s", "<E>", "<L>", "<ang>");
    }
    std::printf("\n");
    for (const auto& block : blocks) {
        std::printf("%5d %5d %7lld  %-16s %6.2f", block.run, block.index, block.events,
                    Date(block.start).c_str(), block.Hours());
        for (size_t d = 0; d < kSeries.size(); d++) {
            const auto rate = Rate(block, d, area);
            std::printf("  %-9s %6zu %-20s %8.3g %6.3g %6.3g", "", block.alphas[d][0].size(),
                        Form("%.3g +- %.2g", rate.first, rate.second), Mean(block.alphas[d][0]),
                        Mean(block.alphas[d][1]), Mean(block.alphas[d][2]));
        }
        std::printf("\n");
    }
    std::printf("\nPeriods without data (more than %g minutes between two events):\n", maxGapMinutes);
    for (const auto& gap : gaps) {
        std::printf("  %s - %s  (%.2f h)\n", Date(gap.first).c_str(), Date(gap.second).c_str(),
                    (gap.second - gap.first) / 3600);
    }

    // The rate against time, each series, the periods without data shaded, the runs on the upper axis
    TCanvas canvas("canvas", "", 1600, 900);
    canvas.SetGrid();
    canvas.SetLogy(logScale);
    canvas.SetTopMargin(0.13);
    canvas.SetBottomMargin(0.12);
    std::vector<std::unique_ptr<TObject>> keep;
    std::array<std::unique_ptr<TGraphErrors>, kSeries.size()> graphs;
    double maximum = 0, minimum = 0;  // minimum: the lowest positive rate (minus its error, if positive)
    for (size_t d = 0; d < kSeries.size(); d++) {
        graphs[d] = std::make_unique<TGraphErrors>();
        for (const auto& block : blocks) {
            if (block.seconds <= 0) continue;
            const auto rate = Rate(block, d, area);
            if (logScale && rate.first <= 0) continue;  // no point at 0 on a logarithmic axis
            const int n = graphs[d]->GetN();
            graphs[d]->SetPoint(n, (block.start + block.end) / 2, rate.first);
            graphs[d]->SetPointError(n, (block.end - block.start) / 2, rate.second);
            maximum = std::max(maximum, rate.first + rate.second);
            if (rate.first <= 0) continue;
            const double low = rate.first > rate.second ? rate.first - rate.second : rate.first;
            minimum = minimum > 0 ? std::min(minimum, low) : low;
        }
        graphs[d]->SetMarkerStyle(20 + d);
        graphs[d]->SetMarkerSize(0.8);
        graphs[d]->SetMarkerColor(kSeriesColors[d]);
        graphs[d]->SetLineColor(kSeriesColors[d]);
    }
    const double margin = std::max(60., 0.02 * (last - first));
    const double x0 = first - margin, x1 = last + margin;
    auto frame = std::make_unique<TH1D>("rateFrame", ";Date (UTC);Alphas cm^{-2} s^{-1}", 100, x0, x1);
    frame->SetDirectory(nullptr);
    frame->GetXaxis()->SetTimeDisplay(1);
    frame->GetXaxis()->SetTimeFormat("#splitline{%d/%m}{%H:%M}%F1970-01-01 00:00:00");
    frame->GetXaxis()->SetTimeOffset(0, "gmt");
    frame->GetXaxis()->SetLabelOffset(0.02);
    frame->GetXaxis()->SetTitleOffset(1.4);
    // The rate axis: from 0 (linear) or half the lowest positive rate (logarithmic) to above the highest
    double y0 = 0, y1 = maximum > 0 ? 1.15 * maximum : 1;
    if (logScale) {
        y0 = minimum > 0 ? 0.5 * minimum : 0.1;
        y1 = maximum > y0 ? 2 * maximum : 10 * y0;
    }
    // The rate at a fraction of the height of the axis (0: bottom, 1: top), linear or logarithmic
    auto axisY = [logScale, y0, y1](double fraction) {
        return logScale ? y0 * std::pow(y1 / y0, fraction) : y0 + fraction * (y1 - y0);
    };
    frame->SetMinimum(y0);
    frame->SetMaximum(y1);
    frame->Draw("axis");
    // The periods without data, "No data" written in those wide enough
    for (const auto& gap : gaps) {
        auto box = std::make_unique<TBox>(gap.first, y0, gap.second, y1);
        box->SetFillColor(kGray);
        box->SetFillStyle(1001);
        box->Draw();
        keep.push_back(std::move(box));
        if (gap.second - gap.first < 0.015 * (x1 - x0)) continue;
        auto text = std::make_unique<TLatex>((gap.first + gap.second) / 2, axisY(0.5), "No data");
        text->SetTextAlign(22);
        text->SetTextAngle(90);
        text->SetTextSize(0.03);
        text->SetTextColor(kGray + 2);
        text->Draw();
        keep.push_back(std::move(text));
    }
    frame->Draw("axis same");  // the axes over the boxes
    // The upper axis: a tick at the start and the end of each run, its number above the middle of it
    const double left = canvas.GetLeftMargin(), width = 1 - left - canvas.GetRightMargin();
    const double top = 1 - canvas.GetTopMargin();
    for (const auto& run : runs) {
        for (double t : {run.start, run.end}) {
            auto tick = std::make_unique<TLine>(t, y1, t, axisY(0.96));
            tick->SetLineWidth(2);
            tick->Draw();
            keep.push_back(std::move(tick));
        }
        const double ndc = left + width * ((run.start + run.end) / 2 - x0) / (x1 - x0);
        auto label = std::make_unique<TLatex>(ndc, top + 0.01, Form("%d", run.number));
        label->SetNDC();
        label->SetTextAlign(21);
        label->SetTextSize(0.03);
        label->Draw();
        keep.push_back(std::move(label));
    }
    auto runTitle = std::make_unique<TLatex>(left + width, top + 0.055, "Run");
    runTitle->SetNDC();
    runTitle->SetTextAlign(31);
    runTitle->SetTextSize(0.035);
    runTitle->Draw();
    const std::string titleText = Form("Rate of the alphas, blocks of %lld events (r < %g mm, E > %g ADC)",
                                       blockEvents, fiducialRadius, minEnergy);
    auto title = std::make_unique<TLatex>(0.01, 0.965, titleText.c_str());
    title->SetNDC();
    title->SetTextSize(0.035);
    title->Draw();
    auto legend = std::make_unique<TLegend>(0.8, 0.72, 0.9, 0.85);
    for (size_t d = 0; d < kSeries.size(); d++) {
        if (graphs[d]->GetN() > 0) graphs[d]->Draw("P");
        legend->AddEntry(graphs[d].get(), kSeries[d], "lp");
    }
    legend->Draw();
    canvas.Print(outputFileName.c_str());
    std::printf("\n%s written\n", outputFileName.c_str());
}
