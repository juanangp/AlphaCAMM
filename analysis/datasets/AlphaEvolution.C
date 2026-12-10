// Evolution of the alphas of AlphaCAMM inside the runs (../DataChain.sh): each run (Dataset_Run<N>.root of
// DataSet.yaml) split in blocks of consecutive events (5000 by default). A block never takes events of two
// runs: the last events of a run join the block before them when they are less than half a block. The
// alphas are the tracks of the line analysis with the origin inside the fiducial radius and the energy over
// the minimum (arguments; by default those of ../plots/Plots.yaml, 100 mm and 1000 ADC), split by their
// direction along the drift axis (tckLineAna_Downwards: downwards, e.g. from the cathode, or upwards, e.g.
// from the readout). A table of the blocks and AlphaEvolution.pdf with
//   1. the rate of the alphas of each direction against time, all the runs: a point per block (its time
//      span), the periods without data shaded ("No data": between the runs, and inside a run two
//      consecutive events further apart than the maximum gap, an argument, 30 minutes by default; not
//      counted in the time of the blocks);
//   2. the origins of the tracks over the minimum energy, each direction, with the fiducial circle (to
//      choose the radius);
//   3. pages per run: the energy, length and angle of each direction, the histograms of its blocks
//      superimposed (each normalized to 1: its shape; the rate is the first page), at most 8 blocks per
//      page (a run with more blocks takes several pages), with the whole run as reference (black, dashed).
// Launched in the folder of the datasets (<output dir>/datasets of DataChain.sh), with the runs (numbers
// separated by spaces; empty: all those of the folder), the events per block, the fiducial radius (mm), the
// minimum energy (ADC) and the maximum gap (minutes):
//   restRoot -l -b -q -e \
//       '.x <AlphaCAMM>/analysis/datasets/AlphaEvolution.C+(".", "70 71 72 73 74", 5000, 100, 1000, 30)'
// The events of a run are taken in the order of its dataset (its files in order, each in time order). The
// ranges of the energy and the length go up to the largest values of the alphas (99.5 % of them, with a
// margin), the same on every page.

#include <ROOT/RDataFrame.hxx>
#include <TAxis.h>
#include <TBox.h>
#include <TCanvas.h>
#include <TEllipse.h>
#include <TGraphErrors.h>
#include <TH1D.h>
#include <TH2D.h>
#include <TLatex.h>
#include <TLegend.h>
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
#include <numeric>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

const std::array<const char*, 2> kDirections = {"Downwards", "Upwards"};
const std::array<int, 2> kDirectionColors = {kBlue + 1, kRed + 1};
// The observables of each alpha: name, axis title and bins
struct Observable {
    const char* name;
    const char* title;
    int bins;
};
const std::array<Observable, 3> kObservables = {
    {{"Energy", "Energy (ADC)", 50}, {"Length", "Length (mm)", 50}, {"Angle", "Angle (rad)", 25}}};
constexpr double kHalfSize = 129.6;  // mm, the readout (+-123 mm) and a margin
constexpr int kHitmapBins = 108;     // 2.4 mm
// The blocks of a page of a run, and their colours (in the order of the blocks)
const std::vector<int> kBlockColors = {kViolet + 1, kBlue + 1, kAzure + 7, kGreen + 2,
                                       kSpring - 6, kOrange - 3, kOrange + 7, kRed + 1};

std::string Date(double unixSeconds, const char* format = "%Y-%m-%d %H:%M") {
    const std::time_t t = static_cast<std::time_t>(unixSeconds);
    char text[32];
    std::strftime(text, sizeof(text), format, std::gmtime(&t));
    return text;
}

// A block of consecutive events of a run, and its alphas of each direction (energy, length and angle)
struct Block {
    int run = 0, index = 0;  // index: the block in its run, from 1
    long long events = 0;
    double start = 0, end = 0, seconds = 0;  // seconds: end - start without the gaps inside
    std::array<std::array<std::vector<double>, 3>, 2> alphas;
    double Hours() const { return seconds / 3600; }
};

// A run: its blocks (first, number) and its periods without data (gaps between two events)
struct Run {
    int number = 0;
    size_t first = 0, blocks = 0;
    double start = 0, end = 0;
    std::vector<std::pair<double, double>> gaps;
};

// The origins of the tracks over the minimum energy, each direction (for the choice of the fiducial radius)
using Origins = std::array<std::unique_ptr<TH2D>, 2>;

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

// A run: its blocks added to blocks, the origins of its tracks over the minimum energy to origins; false if
// it has no events
bool ReadRun(const std::string& fileName, int number, long long blockEvents, double radius, double minEnergy,
             double maxGap, std::vector<Block>& blocks, Origins& origins, Run& run) {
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
    run.first = blocks.size();
    run.blocks = static_cast<size_t>(nBlocks);
    blocks.resize(run.first + nBlocks);
    for (long long i = 0; i < events; i++) {
        const long long b = std::min(i / blockEvents, nBlocks - 1);
        Block& block = blocks[run.first + b];
        const double t = (*time)[i];
        if (block.events == 0 || t < block.start) block.start = t;
        if (block.events == 0 || t > block.end) block.end = t;
        block.events++;
        block.run = number;
        block.index = static_cast<int>(b) + 1;
        const int d = (*direction)[i] > 0 ? 0 : 1;
        if ((*direction)[i] == 0 || (*values[0])[i] <= minEnergy) continue;
        const double xi = (*x)[i], yi = (*y)[i];
        origins[d]->Fill(xi, yi);
        if (xi * xi + yi * yi >= radius * radius) continue;
        for (size_t k = 0; k < values.size(); k++) block.alphas[d][k].push_back((*values[k])[i]);
    }
    // The time of each block without the gaps inside it
    for (size_t b = run.first; b < run.first + run.blocks; b++) {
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

// The rate of the alphas of a direction in a block (per hour) and its statistical error
std::pair<double, double> Rate(const Block& block, size_t d) {
    const double hours = block.Hours(), n = block.alphas[d][0].size();
    if (hours <= 0) return {0, 0};
    return {n / hours, std::sqrt(n) / hours};
}

// The upper edge of the range of an observable: 99.5 % of the alphas of every block, with a margin
double UpperEdge(const std::vector<Block>& blocks, size_t k) {
    if (k == 2) return TMath::Pi();  // the angle
    std::vector<double> all;
    for (const auto& block : blocks) {
        for (const auto& direction : block.alphas) {
            all.insert(all.end(), direction[k].begin(), direction[k].end());
        }
    }
    if (all.empty()) return 1;
    const size_t n = std::min(all.size() - 1, static_cast<size_t>(0.995 * all.size()));
    std::nth_element(all.begin(), all.begin() + n, all.end());
    return all[n] > 0 ? 1.1 * all[n] : 1;
}

// A histogram of some values normalized to 1 (nullptr without values)
std::unique_ptr<TH1D> Normalized(const std::vector<double>& values, const std::string& name, int bins,
                                 double max, int color, int style) {
    if (values.empty()) return nullptr;
    auto h = std::make_unique<TH1D>(name.c_str(), "", bins, 0, max);
    h->SetDirectory(nullptr);
    for (double v : values) h->Fill(v);
    if (h->Integral() > 0) h->Scale(1 / h->Integral());
    h->SetLineColor(color);
    h->SetLineStyle(style);
    h->SetLineWidth(2);
    return h;
}

}  // namespace

void AlphaEvolution(const std::string& directory = ".", const std::string& runList = "",
                    long long blockEvents = 5000, double fiducialRadius = 100, double minEnergy = 1000,
                    double maxGapMinutes = 30, const std::string& outputFileName = "AlphaEvolution.pdf") {
    gStyle->SetOptStat(0);
    gStyle->SetPalette(kBird);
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
    std::vector<Block> blocks;
    std::vector<Run> runs;
    Origins origins;
    for (size_t d = 0; d < kDirections.size(); d++) {
        origins[d] = std::make_unique<TH2D>(Form("origin%zu", d), "", kHitmapBins, -kHalfSize, kHalfSize,
                                            kHitmapBins, -kHalfSize, kHalfSize);
        origins[d]->SetDirectory(nullptr);
    }
    const double maxGap = 60 * maxGapMinutes;  // s
    for (int number : numbers) {
        const std::string fileName = directory + "/Dataset_Run" + std::to_string(number) + ".root";
        Run run;
        if (ReadRun(fileName, number, blockEvents, fiducialRadius, minEnergy, maxGap, blocks, origins, run)) {
            runs.push_back(std::move(run));
        }
    }
    if (runs.empty()) {
        std::printf("No events of Dataset_Run<N>.root of the runs in %s\n", directory.c_str());
        return;
    }
    // The periods without data: inside the runs, and between the runs (in time order)
    std::vector<std::pair<double, double>> gaps;
    std::vector<size_t> order(runs.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(),
              [&runs](size_t a, size_t b) { return runs[a].start < runs[b].start; });
    double first = runs[order[0]].start, last = runs[order[0]].end;
    for (size_t i = 0; i < order.size(); i++) {
        const Run& run = runs[order[i]];
        gaps.insert(gaps.end(), run.gaps.begin(), run.gaps.end());
        if (i > 0 && run.start - last > maxGap) gaps.emplace_back(last, run.start);
        first = std::min(first, run.start);
        last = std::max(last, run.end);
    }
    std::sort(gaps.begin(), gaps.end());

    // Table
    std::printf("\nBlocks of %lld events (a run never mixed with another). Alphas: origin in r < %g mm,\n"
                "energy > %g ADC. Hours: the time of the block without the gaps of more than %g minutes;\n"
                "rates per hour with their statistical error, mean energy (ADC), length (mm) and angle\n"
                "(rad).\n\n",
                blockEvents, fiducialRadius, minEnergy, maxGapMinutes);
    std::printf("%5s %5s %7s  %-16s %6s", "Run", "Block", "Events", "Start (UTC)", "Hours");
    for (const char* name : kDirections) {
        std::printf("  %-9s %6s %-16s %8s %6s %6s", name, "N", "rate/h", "<E>", "<L>", "<ang>");
    }
    std::printf("\n");
    for (const auto& block : blocks) {
        std::printf("%5d %5d %7lld  %-16s %6.2f", block.run, block.index, block.events,
                    Date(block.start).c_str(), block.Hours());
        for (size_t d = 0; d < kDirections.size(); d++) {
            const auto rate = Rate(block, d);
            std::printf("  %-9s %6zu %-16s %8.3g %6.3g %6.3g", "", block.alphas[d][0].size(),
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

    TCanvas canvas("canvas", "", 1600, 1000);
    const std::string pdf = outputFileName;
    canvas.Print((pdf + "[").c_str());
    std::vector<std::unique_ptr<TObject>> keep;
    const std::string fiducial = Form("r < %g mm, E > %g ADC", fiducialRadius, minEnergy);

    // 1. The rate against time, each direction, the periods without data shaded
    {
        canvas.SetGrid();
        canvas.SetBottomMargin(0.12);
        std::array<std::unique_ptr<TGraphErrors>, 2> graphs;
        double maximum = 0;
        for (size_t d = 0; d < kDirections.size(); d++) {
            graphs[d] = std::make_unique<TGraphErrors>();
            for (const auto& block : blocks) {
                if (block.seconds <= 0) continue;
                const auto rate = Rate(block, d);
                const int n = graphs[d]->GetN();
                graphs[d]->SetPoint(n, (block.start + block.end) / 2, rate.first);
                graphs[d]->SetPointError(n, (block.end - block.start) / 2, rate.second);
                maximum = std::max(maximum, rate.first + rate.second);
            }
            graphs[d]->SetMarkerStyle(20 + d);
            graphs[d]->SetMarkerSize(0.8);
            graphs[d]->SetMarkerColor(kDirectionColors[d]);
            graphs[d]->SetLineColor(kDirectionColors[d]);
        }
        const double margin = std::max(60., 0.02 * (last - first));
        const std::string title = "Rate of the alphas, blocks of " + std::to_string(blockEvents) +
                                  " events (" + fiducial + ");Date (UTC);Alphas per hour";
        auto frame = std::make_unique<TH1D>("rateFrame", title.c_str(), 100, first - margin, last + margin);
        frame->SetDirectory(nullptr);
        frame->GetXaxis()->SetTimeDisplay(1);
        frame->GetXaxis()->SetTimeFormat("#splitline{%d/%m}{%H:%M}%F1970-01-01 00:00:00");
        frame->GetXaxis()->SetTimeOffset(0, "gmt");
        frame->GetXaxis()->SetLabelOffset(0.02);
        frame->GetXaxis()->SetTitleOffset(1.4);
        const double y1 = maximum > 0 ? 1.25 * maximum : 1;
        frame->SetMinimum(0);
        frame->SetMaximum(y1);
        frame->Draw("axis");
        // The periods without data, "No data" written in those wide enough
        const double width = last - first + 2 * margin;
        for (const auto& gap : gaps) {
            auto box = std::make_unique<TBox>(gap.first, 0, gap.second, y1);
            box->SetFillColor(kGray);
            box->SetFillStyle(1001);
            box->Draw();
            keep.push_back(std::move(box));
            if (gap.second - gap.first < 0.015 * width) continue;
            auto text = std::make_unique<TLatex>((gap.first + gap.second) / 2, 0.5 * y1, "No data");
            text->SetTextAlign(22);
            text->SetTextAngle(90);
            text->SetTextSize(0.03);
            text->SetTextColor(kGray + 2);
            text->Draw();
            keep.push_back(std::move(text));
        }
        // The runs: their number above their blocks
        for (const auto& run : runs) {
            auto text = std::make_unique<TLatex>((run.start + run.end) / 2, 1.1 * maximum,
                                                 Form("Run %d", run.number));
            text->SetTextAlign(21);
            text->SetTextSize(0.025);
            text->Draw();
            keep.push_back(std::move(text));
        }
        frame->Draw("axis same");  // the axes over the boxes
        auto legend = std::make_unique<TLegend>(0.8, 0.8, 0.9, 0.88);
        for (size_t d = 0; d < kDirections.size(); d++) {
            if (graphs[d]->GetN() > 0) graphs[d]->Draw("P");
            legend->AddEntry(graphs[d].get(), kDirections[d], "lp");
        }
        legend->Draw();
        canvas.Print(pdf.c_str());
        keep.push_back(std::move(frame));
        keep.push_back(std::move(legend));
        for (auto& g : graphs) keep.push_back(std::move(g));
        canvas.SetGrid(0, 0);
        canvas.SetBottomMargin(0.1);
    }

    // 2. The origins of the tracks over the minimum energy, with the fiducial circle
    {
        canvas.Clear();
        canvas.Divide(2, 1);
        for (size_t d = 0; d < kDirections.size(); d++) {
            canvas.cd(d + 1);
            gPad->SetRightMargin(0.14);
            gPad->SetLogz();
            origins[d]->SetTitle(Form("Origins, %s, E > %g ADC (circle: r = %g mm);X (mm);Y (mm)",
                                      kDirections[d], minEnergy, fiducialRadius));
            origins[d]->Draw("colz");
            auto circle = std::make_unique<TEllipse>(0, 0, fiducialRadius, fiducialRadius);
            circle->SetFillStyle(0);
            circle->SetLineColor(kBlack);
            circle->SetLineStyle(2);
            circle->SetLineWidth(2);
            circle->Draw();
            keep.push_back(std::move(circle));
        }
        canvas.Print(pdf.c_str());
    }

    // 3. Pages per run: the histograms of its blocks (at most kBlockColors.size() per page) and of the run
    std::array<double, 3> upper;
    for (size_t k = 0; k < kObservables.size(); k++) upper[k] = UpperEdge(blocks, k);
    const size_t perPage = kBlockColors.size();
    int page = 0;
    for (const auto& run : runs) {
        // The alphas of the whole run, each direction and observable
        std::array<std::array<std::vector<double>, 3>, 2> all;
        size_t runAlphas = 0;
        for (size_t b = run.first; b < run.first + run.blocks; b++) {
            for (size_t d = 0; d < kDirections.size(); d++) {
                for (size_t k = 0; k < kObservables.size(); k++) {
                    const auto& v = blocks[b].alphas[d][k];
                    all[d][k].insert(all[d][k].end(), v.begin(), v.end());
                }
                runAlphas += blocks[b].alphas[d][0].size();
            }
        }
        for (size_t from = 0; from < run.blocks; from += perPage) {
            const size_t to = std::min(run.blocks, from + perPage);  // blocks [from, to) of the run
            page++;
            canvas.Clear();
            const std::string pageStart = Date(blocks[run.first + from].start);
            const std::string pageEnd = Date(blocks[run.first + to - 1].end);
            auto title = std::make_unique<TLatex>(
                0.01, 0.975,
                Form("Run %d: blocks %zu-%zu of %zu (%lld events each), %s - %s; %zu alphas in the run (%s)",
                     run.number, from + 1, to, run.blocks, blockEvents, pageStart.c_str(), pageEnd.c_str(),
                     runAlphas, fiducial.c_str()));
            title->SetNDC();
            title->SetTextSize(0.022);
            title->Draw();
            keep.push_back(std::move(title));
            // The pads, deleted by the canvas when it is cleared (as those of Divide)
            auto* plots = new TPad(Form("plots%d", page), "", 0, 0, 0.84, 0.95);
            auto* side = new TPad(Form("side%d", page), "", 0.84, 0, 1, 0.95);
            plots->SetBit(kCanDelete);
            side->SetBit(kCanDelete);
            plots->Draw();
            side->Draw();
            plots->Divide(3, 2);
            std::vector<TH1D*> legendEntries(to - from, nullptr);
            TH1D* runEntry = nullptr;
            for (size_t d = 0; d < kDirections.size(); d++) {
                for (size_t k = 0; k < kObservables.size(); k++) {
                    const auto& observable = kObservables[k];
                    plots->cd(1 + 3 * d + k);
                    gPad->SetGrid();
                    std::vector<std::unique_ptr<TH1D>> histograms;
                    const std::string tag = Form("%d_%zu_%zu_%zu", run.number, from, d, k);
                    for (size_t i = from; i < to; i++) {
                        const std::string name = "b" + std::to_string(i) + "_" + tag;
                        const auto& values = blocks[run.first + i].alphas[d][k];
                        const int color = kBlockColors[i - from];
                        auto h = Normalized(values, name, observable.bins, upper[k], color, 1);
                        if (!h) continue;
                        if (!legendEntries[i - from]) legendEntries[i - from] = h.get();
                        histograms.push_back(std::move(h));
                    }
                    auto whole = Normalized(all[d][k], "run" + tag, observable.bins, upper[k], kBlack, 2);
                    if (whole) {
                        if (!runEntry) runEntry = whole.get();
                        histograms.push_back(std::move(whole));
                    }
                    double maximum = 0;
                    for (const auto& h : histograms) maximum = std::max(maximum, h->GetMaximum());
                    const std::string padTitle = std::string(kDirections[d]) + ": " + observable.name + ";" +
                                                 observable.title + ";Fraction of the alphas";
                    auto frame = std::make_unique<TH1D>(("frame" + tag).c_str(), padTitle.c_str(),
                                                        observable.bins, 0, upper[k]);
                    frame->SetDirectory(nullptr);
                    frame->SetMinimum(0);
                    frame->SetMaximum(maximum > 0 ? 1.15 * maximum : 1);
                    frame->GetXaxis()->SetTitleSize(0.05);
                    frame->GetXaxis()->SetLabelSize(0.045);
                    frame->GetYaxis()->SetTitleSize(0.05);
                    frame->GetYaxis()->SetLabelSize(0.045);
                    frame->Draw("axis");
                    for (auto& h : histograms) h->Draw("hist same");
                    keep.push_back(std::move(frame));
                    for (auto& h : histograms) keep.push_back(std::move(h));
                }
            }
            // The legend: the colour of each block, its start and its alphas of each direction
            side->cd();
            auto legend = std::make_unique<TLegend>(0.02, 0.1, 0.98, 0.9);
            legend->SetHeader("#splitline{Block, start}{alphas down / up}");
            legend->SetTextSize(0.07);
            for (size_t i = from; i < to; i++) {
                const Block& block = blocks[run.first + i];
                if (!legendEntries[i - from]) continue;
                const std::string start = Date(block.start, "%d/%m %H:%M");
                legend->AddEntry(legendEntries[i - from],
                                 Form("%d: %s, %zu / %zu", block.index, start.c_str(),
                                      block.alphas[0][0].size(), block.alphas[1][0].size()),
                                 "l");
            }
            if (runEntry) legend->AddEntry(runEntry, Form("Run %d", run.number), "l");
            legend->Draw();
            keep.push_back(std::move(legend));
            canvas.cd();
            canvas.Print(pdf.c_str());
        }
    }
    canvas.Print((pdf + "]").c_str());
    std::printf("\n%s written\n", pdf.c_str());
}
