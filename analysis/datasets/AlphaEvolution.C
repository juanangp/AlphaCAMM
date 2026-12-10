// Evolution of the alphas of AlphaCAMM inside the runs (../DataChain.sh): each run (Dataset_Run<N>.root of
// DataSet.yaml) split in blocks of consecutive events (5000 by default). A block never takes events of two
// runs: the last events of a run join the block before them when they are less than half a block. The
// alphas are the tracks of the line analysis with the origin inside the fiducial radius and the energy over
// the minimum (arguments; by default those of ../plots/Plots.yaml, 100 mm and 1000 ADC), split by their
// direction along the drift axis (tckLineAna_Downwards: downwards, e.g. from the cathode, or upwards, e.g.
// from the readout). All the runs in the same plots. A table of the blocks and AlphaEvolution.pdf with
//   1. the rate of the alphas of each direction in each block (the runs one after the other, separated by
//      dashed lines);
//   2. the origins of the tracks over the minimum energy of all the blocks, each direction, with the
//      fiducial circle (to choose the radius);
//   3. a page per direction: the energy, length and angle of each block, the histograms of the blocks
//      superimposed (each normalized to 1, its shape: the rate is the first page), a colour per block from
//      the first (violet) to the last (red).
// Launched in the folder of the datasets (<output dir>/datasets of DataChain.sh), with the runs (numbers
// separated by spaces; empty: all those of the folder), the events per block, the fiducial radius (mm) and
// the minimum energy (ADC):
//   restRoot -l -b -q -e \
//       '.x <AlphaCAMM>/analysis/datasets/AlphaEvolution.C+(".", "70 71 72 73 74", 5000, 100, 1000)'
// The events of a run are taken in the order of its dataset (its files in order, each in time order). The
// rate of a block is over the time between its first and last events. The ranges of the energy and the
// length go up to the largest values of the alphas (99.5 % of them, with a margin).

#include <ROOT/RDataFrame.hxx>
#include <TAxis.h>
#include <TCanvas.h>
#include <TEllipse.h>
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

const std::array<const char*, 2> kDirections = {"Downwards", "Upwards"};
const std::array<int, 2> kDirectionColors = {kBlue + 1, kRed + 1};
// The observables of each alpha: name, axis title and bins
struct Observable {
    const char* name;
    const char* title;
    int bins;
};
const std::array<Observable, 3> kObservables = {
    {{"Energy", "Energy (ADC)", 60}, {"Length", "Length (mm)", 60}, {"Angle", "Angle (rad)", 30}}};
constexpr double kHalfSize = 129.6;  // mm, the readout (+-123 mm) and a margin
constexpr int kHitmapBins = 108;     // 2.4 mm

std::string Date(double unixSeconds) {
    const std::time_t t = static_cast<std::time_t>(unixSeconds);
    char text[32];
    std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M", std::gmtime(&t));
    return text;
}

// A block of consecutive events of a run, and its alphas of each direction (energy, length and angle)
struct Block {
    int run = 0, index = 0;  // index: the block in its run, from 1
    long long events = 0;
    double start = 0, end = 0;
    std::array<std::array<std::vector<double>, 3>, 2> alphas;
    double Hours() const { return (end - start) / 3600; }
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

// The blocks of a run, added to blocks; the origins of its tracks over the minimum energy, to origins
void ReadBlocks(const std::string& fileName, int number, long long blockEvents, double radius,
                double minEnergy, std::vector<Block>& blocks, Origins& origins) {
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
        return;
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
        const int d = (*direction)[i] > 0 ? 0 : 1;
        if ((*direction)[i] == 0 || (*values[0])[i] <= minEnergy) continue;
        const double xi = (*x)[i], yi = (*y)[i];
        origins[d]->Fill(xi, yi);
        if (xi * xi + yi * yi >= radius * radius) continue;
        for (size_t k = 0; k < values.size(); k++) block.alphas[d][k].push_back((*values[k])[i]);
    }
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

// The colour of a block: from the first (violet) to the last (red) of the palette
int BlockColor(size_t b, size_t nBlocks) {
    const int colors = gStyle->GetNumberOfColors();
    if (colors <= 0) return kBlack;
    const size_t i = nBlocks > 1 ? b * (colors - 1) / (nBlocks - 1) : 0;
    return gStyle->GetColorPalette(static_cast<int>(i));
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
                    long long blockEvents = 5000, double fiducialRadius = 100, double minEnergy = 1000,
                    const std::string& outputFileName = "AlphaEvolution.pdf") {
    gStyle->SetOptStat(0);
    gStyle->SetPalette(kRainBow);
    if (blockEvents <= 0 || fiducialRadius <= 0) {
        std::printf("The events per block and the fiducial radius must be positive\n");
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
    Origins origins;
    for (size_t d = 0; d < kDirections.size(); d++) {
        origins[d] = std::make_unique<TH2D>(Form("origin%zu", d), "", kHitmapBins, -kHalfSize, kHalfSize,
                                            kHitmapBins, -kHalfSize, kHalfSize);
        origins[d]->SetDirectory(nullptr);
    }
    for (int number : numbers) {
        const std::string fileName = directory + "/Dataset_Run" + std::to_string(number) + ".root";
        ReadBlocks(fileName, number, blockEvents, fiducialRadius, minEnergy, blocks, origins);
    }
    if (blocks.empty()) {
        std::printf("No events of Dataset_Run<N>.root of the runs in %s\n", directory.c_str());
        return;
    }
    const size_t nBlocks = blocks.size();

    // Table
    std::printf("\nBlocks of %lld events (a run never mixed with another). Alphas: origin in r < %g mm,\n"
                "energy > %g ADC; rates per hour with their statistical error, mean energy (ADC), length\n"
                "(mm) and angle (rad).\n\n",
                blockEvents, fiducialRadius, minEnergy);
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

    TCanvas canvas("canvas", "", 1600, 1000);
    const std::string pdf = outputFileName;
    canvas.Print((pdf + "[").c_str());
    std::vector<std::unique_ptr<TObject>> keep;
    const std::string fiducial = Form("r < %g mm, E > %g ADC", fiducialRadius, minEnergy);

    // 1. The rate of each block, each direction
    {
        canvas.SetGrid();
        std::array<std::unique_ptr<TGraphErrors>, 2> graphs;
        double maximum = 0;
        for (size_t d = 0; d < kDirections.size(); d++) {
            graphs[d] = std::make_unique<TGraphErrors>();
            for (size_t b = 0; b < nBlocks; b++) {
                const auto rate = Rate(blocks[b], d);
                graphs[d]->SetPoint(b, b + 1 + (d == 0 ? -0.1 : 0.1), rate.first);
                graphs[d]->SetPointError(b, 0, rate.second);
                maximum = std::max(maximum, rate.first + rate.second);
            }
            graphs[d]->SetMarkerStyle(20 + d);
            graphs[d]->SetMarkerSize(0.8);
            graphs[d]->SetMarkerColor(kDirectionColors[d]);
            graphs[d]->SetLineColor(kDirectionColors[d]);
        }
        const std::string title = "Rate of the alphas (" + fiducial + ");Block (" +
                                  std::to_string(blockEvents) + " events);Alphas per hour";
        auto frame = std::make_unique<TH1D>("rateFrame", title.c_str(), static_cast<int>(nBlocks), 0.5,
                                            nBlocks + 0.5);
        frame->SetDirectory(nullptr);
        LabelRuns(*frame->GetXaxis(), blocks);
        const double y1 = maximum > 0 ? 1.2 * maximum : 1;
        frame->SetMinimum(0);
        frame->SetMaximum(y1);
        frame->Draw("axis");
        DrawSeparators(blocks, 0, y1, keep);
        auto legend = std::make_unique<TLegend>(0.75, 0.8, 0.9, 0.9);
        for (size_t d = 0; d < kDirections.size(); d++) {
            graphs[d]->Draw("P");
            legend->AddEntry(graphs[d].get(), kDirections[d], "lp");
        }
        legend->Draw();
        canvas.Print(pdf.c_str());
        keep.push_back(std::move(frame));
        keep.push_back(std::move(legend));
        for (auto& g : graphs) keep.push_back(std::move(g));
        canvas.SetGrid(0, 0);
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

    // 3. A page per direction: the histograms of the blocks superimposed, each normalized to 1
    std::array<double, 3> upper;
    for (size_t k = 0; k < kObservables.size(); k++) upper[k] = UpperEdge(blocks, k);
    for (size_t d = 0; d < kDirections.size(); d++) {
        canvas.Clear();
        canvas.Divide(2, 2);
        std::vector<TH1D*> legendEntries(nBlocks, nullptr);
        for (size_t k = 0; k < kObservables.size(); k++) {
            const auto& observable = kObservables[k];
            canvas.cd(k + 1);
            std::vector<std::unique_ptr<TH1D>> histograms;
            double maximum = 0;
            for (size_t b = 0; b < nBlocks; b++) {
                const auto& values = blocks[b].alphas[d][k];
                if (values.empty()) continue;
                auto h = std::make_unique<TH1D>(Form("h%zu_%zu_%zu", d, k, b), "", observable.bins, 0,
                                                upper[k]);
                h->SetDirectory(nullptr);
                for (double v : values) h->Fill(v);
                if (h->Integral() > 0) h->Scale(1 / h->Integral());
                h->SetLineColor(BlockColor(b, nBlocks));
                h->SetLineWidth(2);
                maximum = std::max(maximum, h->GetMaximum());
                if (k == 0) legendEntries[b] = h.get();
                histograms.push_back(std::move(h));
            }
            if (histograms.empty()) continue;
            const std::string title = std::string(kDirections[d]) + ": " + observable.name + " (" + fiducial +
                                      ");" + observable.title + ";Fraction of the alphas of the block";
            for (size_t i = 0; i < histograms.size(); i++) {
                auto& h = *histograms[i];
                h.SetTitle(title.c_str());
                h.SetMaximum(1.15 * maximum);
                h.SetMinimum(0);
                h.Draw(i == 0 ? "hist" : "hist same");
            }
            for (auto& h : histograms) keep.push_back(std::move(h));
        }
        // The legend: the colour of each block
        canvas.cd(4);
        size_t entries = 0;
        for (auto* h : legendEntries) entries += h != nullptr;
        const int columns = static_cast<int>(std::max<size_t>(1, (entries + 24) / 25));
        auto legend = std::make_unique<TLegend>(0.05, 0.05, 0.95, 0.95);
        legend->SetNColumns(columns);
        legend->SetHeader(
            Form("%s: blocks of %lld events (alphas of the block)", kDirections[d], blockEvents));
        for (size_t b = 0; b < nBlocks; b++) {
            if (!legendEntries[b]) continue;
            legend->AddEntry(legendEntries[b],
                             Form("Run %d, %d (%zu)", blocks[b].run, blocks[b].index,
                                  blocks[b].alphas[d][0].size()),
                             "l");
        }
        legend->Draw();
        keep.push_back(std::move(legend));
        canvas.Print(pdf.c_str());
    }
    canvas.Print((pdf + "]").c_str());
    std::printf("\n%s written\n", pdf.c_str());
}
