// Summary of the runs of AlphaCAMM (../DataChain.sh): for each run (Dataset_Run<N>.root of DataSet.yaml), the
// alphas, the tracks of the line analysis with the cuts of ../plots/Plots.yaml (origin in r < 100 mm,
// energy over 1000 ADC), split by their direction along the drift axis (tckLineAna_Downwards):
//   - downwards (> 0): the origin farther from the readout than the end, e.g. an alpha from the cathode or
//     the sample on it, towards the readout;
//   - upwards (< 0): towards the cathode, e.g. from the readout plane;
// the tracks with an unknown direction (0) in neither. A table (runs: files, start, length, events, alphas of
// each direction with their rate and statistical error) and DataChainSummary.pdf, with
//   1. the rate of each run, each direction;
//   2. the energy spectra of each direction (rate per bin, a colour per run);
//   3. the rate against time of each direction (a colour per run);
//   4. a page per run: the origins of the alphas of each direction (with the fiducial ring), their energy,
//      length and angle, and the length against the energy.
// Launched in the folder of the datasets (<output dir>/datasets of DataChain.sh), all the runs of the folder:
//   restRoot -l -b -q -e '.x <AlphaCAMM>/analysis/datasets/DataChainSummary.C+'
// or the folder of the datasets and the runs (numbers separated by spaces) as arguments:
//   restRoot -l -b -q -e '.x <AlphaCAMM>/analysis/datasets/DataChainSummary.C+(".", "49 51 52")'
// The rates are per hour, over the time of the runs (the sum of the lengths of their files). The energy is
// timeCorrection_Energy, the gain corrected in time (TimeCorrection.yaml), in the runs that have it, and
// tckLineAna_Energy in the others (the table says which); the cut of 1000 ADC is on tckLineAna_Energy.

#include <ROOT/RDataFrame.hxx>
#include <TAxis.h>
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
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

// The alphas (../plots/Plots.yaml: fiducial)
constexpr double kFiducialRadius = 100;  // mm
constexpr double kMinEnergy = 1000;      // ADC
// The directions: the cut on tckLineAna_Downwards and the name
const std::array<std::pair<const char*, const char*>, 2> kDirections = {
    {{"tckLineAna_Downwards > 0", "Downwards"}, {"tckLineAna_Downwards < 0", "Upwards"}}};
// The histograms, as ../plots/Plots.yaml but the energy up to 1e6 ADC (the alphas of the data: ~2e5)
constexpr int kEnergyBins = 100;
constexpr double kEnergyMax = 1e6;  // ADC
constexpr int kLengthBins = 100;
constexpr double kLengthMax = 100;  // mm
constexpr int kAngleBins = 50;
constexpr double kHalfSize = 129.6;  // mm, the readout (+-123 mm) and a margin
constexpr int kHitmapBins = 108;     // 2.4 mm
// The rate against time: about kTimeBins bins per run, at least an hour each
constexpr int kTimeBins = 20;
const std::vector<int> kColors = {kRed + 1, kBlue + 1, kGreen + 2, kMagenta + 1, kOrange + 7, kCyan + 2,
                                  kViolet + 1, kGray + 2, kYellow + 3, kPink + 1};

int Color(size_t i) { return kColors[i % kColors.size()]; }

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

// A histogram of RDataFrame kept after the data frame (no directory)
template <class T>
std::unique_ptr<T> Detach(const T& h, const std::string& name) {
    auto copy = std::unique_ptr<T>(static_cast<T*>(h.Clone(name.c_str())));
    copy->SetDirectory(nullptr);
    return copy;
}

// The alphas of a direction in a run
struct Direction {
    long long counts = 0;
    double rate = 0, error = 0;  // per hour
    std::unique_ptr<TH1D> energy, length, angle, time;
    std::unique_ptr<TH2D> origin;
};

struct Run {
    int number = 0;
    std::string tag, type;
    size_t files = 0;
    double start = 0, end = 0, seconds = 0;
    long long events = 0, alphas = 0;
    std::string energyColumn;  // timeCorrection_Energy, or tckLineAna_Energy without the correction
    std::array<Direction, 2> directions;
    std::unique_ptr<TH2D> lengthEnergy;  // all the alphas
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

Run ReadRun(const std::string& fileName, int number) {
    Run run;
    run.number = number;
    TRestDataSet dataSet(fileName);
    const auto& runs = dataSet.GetRuns();
    run.files = runs.size();
    if (!runs.empty()) {
        run.tag = runs[0].run->GetRunTag();
        run.type = runs[0].run->GetRunType();
        run.start = runs[0].run->GetStartTime();
        run.end = runs[0].run->GetEndTime();
        for (const auto& r : runs) {
            run.start = std::min(run.start, r.run->GetStartTime());
            run.end = std::max(run.end, r.run->GetEndTime());
        }
    }
    run.seconds = dataSet.GetTotalTime();
    const double hours = run.seconds / 3600;
    // The bins in time: about kTimeBins in the run, at least an hour each
    const double binSeconds = std::max(3600., (run.end - run.start) / kTimeBins);
    const int timeBins = std::max(1, static_cast<int>(std::ceil((run.end - run.start) / binSeconds)));

    auto frame = dataSet.GetDataFrame();
    run.energyColumn =
        frame.HasColumn("timeCorrection_Energy") ? "timeCorrection_Energy" : "tckLineAna_Energy";
    auto all = frame.Count();
    auto alphas = frame.Filter(Alphas())
                      .Define("time", "double(timeSeconds)")
                      .Define("energy", "double(" + run.energyColumn + ")")
                      .Define("length", "double(tckLineAna_Length)")
                      .Define("angle", "double(tckLineAna_Angle)")
                      .Define("x", "double(tckLineAna_OriginX)")
                      .Define("y", "double(tckLineAna_OriginY)");
    auto nAlphas = alphas.Count();
    auto lengthEnergy = alphas.Histo2D({"lengthEnergy", "", kLengthBins, 0, kLengthMax, kEnergyBins, 0,
                                        kEnergyMax},
                                       "length", "energy");
    std::array<ROOT::RDF::RResultPtr<ULong64_t>, 2> counts;
    std::array<ROOT::RDF::RResultPtr<TH1D>, 2> energy, length, angle, time;
    std::array<ROOT::RDF::RResultPtr<TH2D>, 2> origin;
    for (size_t d = 0; d < kDirections.size(); d++) {
        auto selected = alphas.Filter(kDirections[d].first);
        counts[d] = selected.Count();
        energy[d] = selected.Histo1D({"energy", "", kEnergyBins, 0, kEnergyMax}, "energy");
        length[d] = selected.Histo1D({"length", "", kLengthBins, 0, kLengthMax}, "length");
        angle[d] = selected.Histo1D({"angle", "", kAngleBins, 0, TMath::Pi()}, "angle");
        const double timeEnd = run.start + timeBins * binSeconds;
        time[d] = selected.Histo1D({"time", "", timeBins, run.start, timeEnd}, "time");
        origin[d] = selected.Histo2D(
            {"origin", "", kHitmapBins, -kHalfSize, kHalfSize, kHitmapBins, -kHalfSize, kHalfSize}, "x", "y");
    }
    run.events = static_cast<long long>(*all);
    run.alphas = static_cast<long long>(*nAlphas);
    const std::string name = "run" + std::to_string(number);
    run.lengthEnergy = Detach(*lengthEnergy, name + "_lengthEnergy");
    for (size_t d = 0; d < kDirections.size(); d++) {
        auto& direction = run.directions[d];
        const std::string tag = name + "_" + kDirections[d].second;
        direction.counts = static_cast<long long>(*counts[d]);
        if (hours > 0) {
            direction.rate = direction.counts / hours;
            direction.error = std::sqrt(static_cast<double>(direction.counts)) / hours;
        }
        direction.energy = Detach(*energy[d], tag + "_energy");
        direction.length = Detach(*length[d], tag + "_length");
        direction.angle = Detach(*angle[d], tag + "_angle");
        direction.time = Detach(*time[d], tag + "_time");
        direction.origin = Detach(*origin[d], tag + "_origin");
    }
    return run;
}

// A cell of the table: the counts and the rate per hour with its statistical error
std::string Cell(const Direction& d) {
    return Form("%lld  %.3g +- %.2g", d.counts, d.rate, d.error);
}

// The title of the current pad (a frame drawn with "axis" has none), kept in keep
void PadTitle(const std::string& text, std::vector<std::unique_ptr<TObject>>& keep) {
    auto title = std::make_unique<TLatex>(0.5, 0.95, text.c_str());
    title->SetNDC();
    title->SetTextAlign(22);
    title->SetTextSize(0.05);
    title->Draw();
    keep.push_back(std::move(title));
}

// The fiducial ring on the current pad, kept in keep
void DrawRing(std::vector<std::unique_ptr<TObject>>& keep) {
    auto ring = std::make_unique<TEllipse>(0, 0, kFiducialRadius, kFiducialRadius);
    ring->SetFillStyle(0);
    ring->SetLineColor(kBlack);
    ring->SetLineStyle(2);
    ring->SetLineWidth(2);
    ring->Draw();
    keep.push_back(std::move(ring));
}

// A histogram of the run page: drawn with its axis titles and colour
void DrawHistogram(TH1& h, const char* xTitle, const char* yTitle, int color, const char* option) {
    h.SetLineColor(color);
    h.SetLineWidth(2);
    h.GetXaxis()->SetTitle(xTitle);
    h.GetYaxis()->SetTitle(yTitle);
    h.Draw(option);
}

}  // namespace

void DataChainSummary(const std::string& directory = ".", const std::string& runList = "",
                      const std::string& outputFileName = "DataChainSummary.pdf") {
    gStyle->SetOptStat(0);
    gStyle->SetPalette(kBird);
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
    if (numbers.empty()) {
        std::printf("No Dataset_Run<N>.root of the runs in %s\n", directory.c_str());
        return;
    }
    std::vector<Run> runs;
    for (int number : numbers) {
        runs.push_back(ReadRun(directory + "/Dataset_Run" + std::to_string(number) + ".root", number));
    }

    // Table
    std::printf("\nAlphas: origin in r < %.0f mm, energy > %.0f ADC (../plots/Plots.yaml); downwards: the\n"
                "origin farther from the readout than the end (e.g. from the cathode), upwards: towards the\n"
                "cathode. Rates per hour with their statistical error.\n\n",
                kFiducialRadius, kMinEnergy);
    std::printf("%5s  %-20s %-12s %5s  %-16s %7s %9s %7s  %-24s %-24s %s\n", "Run", "Tag", "Type", "Files",
                "Start (UTC)", "Hours", "Events", "Alphas", "Downwards (N, rate/h)", "Upwards (N, rate/h)",
                "Energy");
    for (const auto& run : runs) {
        std::printf("%5d  %-20s %-12s %5zu  %-16s %7.2f %9lld %7lld  %-24s %-24s %s\n", run.number,
                    run.tag.c_str(), run.type.c_str(), run.files, Date(run.start).c_str(), run.seconds / 3600,
                    run.events, run.alphas, Cell(run.directions[0]).c_str(), Cell(run.directions[1]).c_str(),
                    run.energyColumn.c_str());
    }

    TCanvas canvas("canvas", "", 1600, 1000);
    const std::string pdf = outputFileName;
    canvas.Print((pdf + "[").c_str());
    std::vector<std::unique_ptr<TObject>> keep;

    // 1. The rate of each run, each direction
    {
        canvas.Clear();
        canvas.SetGrid();
        std::array<std::unique_ptr<TGraphErrors>, 2> graphs;
        double maximum = 0;
        for (size_t d = 0; d < kDirections.size(); d++) {
            graphs[d] = std::make_unique<TGraphErrors>();
            for (size_t i = 0; i < runs.size(); i++) {
                const auto& direction = runs[i].directions[d];
                graphs[d]->SetPoint(i, i + 1 + (d == 0 ? -0.1 : 0.1), direction.rate);
                graphs[d]->SetPointError(i, 0, direction.error);
                maximum = std::max(maximum, direction.rate + direction.error);
            }
            graphs[d]->SetMarkerStyle(20 + d);
            graphs[d]->SetMarkerColor(d == 0 ? kBlue + 1 : kRed + 1);
            graphs[d]->SetLineColor(d == 0 ? kBlue + 1 : kRed + 1);
        }
        auto frame = std::make_unique<TH1D>("rateFrame", "Rate of the alphas;Run;Alphas per hour",
                                            static_cast<int>(runs.size()), 0.5, runs.size() + 0.5);
        frame->SetDirectory(nullptr);
        for (size_t i = 0; i < runs.size(); i++) {
            frame->GetXaxis()->SetBinLabel(i + 1, std::to_string(runs[i].number).c_str());
        }
        frame->SetMaximum(maximum > 0 ? 1.2 * maximum : 1);
        frame->SetMinimum(0);
        frame->Draw("axis");
        PadTitle("Rate of the alphas", keep);
        auto legend = std::make_unique<TLegend>(0.75, 0.8, 0.9, 0.9);
        for (size_t d = 0; d < kDirections.size(); d++) {
            graphs[d]->Draw("P");
            legend->AddEntry(graphs[d].get(), kDirections[d].second, "lp");
        }
        legend->Draw();
        canvas.Print(pdf.c_str());
        keep.push_back(std::move(frame));
        keep.push_back(std::move(legend));
        for (auto& g : graphs) keep.push_back(std::move(g));
        canvas.SetGrid(0, 0);
    }

    // 2. The energy spectra of each direction (rate per bin)
    {
        canvas.Clear();
        canvas.Divide(2, 1);
        for (size_t d = 0; d < kDirections.size(); d++) {
            canvas.cd(d + 1);
            gPad->SetLogy();
            auto legend = std::make_unique<TLegend>(0.65, 0.65, 0.88, 0.88);
            double maximum = 0;
            std::vector<std::unique_ptr<TH1D>> spectra;
            for (size_t i = 0; i < runs.size(); i++) {
                auto h = Detach(*runs[i].directions[d].energy, Form("spectrum%zu_%zu", d, i));
                if (runs[i].seconds > 0) h->Scale(3600 / runs[i].seconds);
                maximum = std::max(maximum, h->GetMaximum());
                spectra.push_back(std::move(h));
            }
            for (size_t i = 0; i < runs.size(); i++) {
                auto& h = *spectra[i];
                h.SetTitle(Form("%s;Energy (ADC);Alphas per hour per bin", kDirections[d].second));
                h.SetMaximum(maximum > 0 ? 3 * maximum : 1);
                h.SetMinimum(maximum > 0 ? maximum * 1e-4 : 0.1);
                DrawHistogram(h, "Energy (ADC)", "Alphas per hour per bin", Color(i),
                              i == 0 ? "hist" : "hist same");
                legend->AddEntry(&h, Form("Run %d", runs[i].number), "l");
            }
            legend->Draw();
            keep.push_back(std::move(legend));
            for (auto& h : spectra) keep.push_back(std::move(h));
        }
        canvas.Print(pdf.c_str());
    }

    // 3. The rate against time of each direction
    {
        canvas.Clear();
        canvas.Divide(1, 2);
        double first = runs[0].start, last = runs[0].end;
        for (const auto& run : runs) {
            first = std::min(first, run.start);
            last = std::max(last, run.end);
        }
        for (size_t d = 0; d < kDirections.size(); d++) {
            canvas.cd(d + 1);
            gPad->SetGrid();
            gPad->SetRightMargin(0.1);  // the legend of the runs
            std::vector<std::unique_ptr<TGraphErrors>> graphs;
            double maximum = 0;
            for (size_t i = 0; i < runs.size(); i++) {
                const auto& h = *runs[i].directions[d].time;
                auto graph = std::make_unique<TGraphErrors>();
                const double hours = h.GetBinWidth(1) / 3600;
                for (int b = 1; b <= h.GetNbinsX(); b++) {
                    // Only the bins inside the run (the last one may end after it)
                    const double lo = h.GetBinLowEdge(b), hi = std::min(lo + h.GetBinWidth(b), runs[i].end);
                    if (hi <= lo) continue;
                    const double binHours = std::min(hours, (hi - lo) / 3600);
                    const int n = graph->GetN();
                    graph->SetPoint(n, (lo + hi) / 2, h.GetBinContent(b) / binHours);
                    graph->SetPointError(n, (hi - lo) / 2, std::sqrt(h.GetBinContent(b)) / binHours);
                    const double content = h.GetBinContent(b);
                    maximum = std::max(maximum, (content + std::sqrt(content)) / binHours);
                }
                graph->SetMarkerStyle(20);
                graph->SetMarkerSize(0.6);
                graph->SetMarkerColor(Color(i));
                graph->SetLineColor(Color(i));
                graphs.push_back(std::move(graph));
            }
            const double margin = 0.02 * (last - first);
            const std::string frameTitle = std::string(kDirections[d].second) + ";Date (UTC);Alphas per hour";
            auto frame = std::make_unique<TH1D>(Form("timeFrame%zu", d), frameTitle.c_str(), 100,
                                                first - margin, last + margin);
            frame->SetDirectory(nullptr);
            frame->GetXaxis()->SetTimeDisplay(1);
            frame->GetXaxis()->SetTimeFormat("%d/%m %H:%M%F1970-01-01 00:00:00");
            frame->GetXaxis()->SetTimeOffset(0, "gmt");
            frame->SetMinimum(0);
            frame->SetMaximum(maximum > 0 ? 1.2 * maximum : 1);
            frame->Draw("axis");
            PadTitle(kDirections[d].second, keep);
            auto legend = std::make_unique<TLegend>(0.91, 0.1, 0.99, 0.9);
            for (size_t i = 0; i < graphs.size(); i++) {
                graphs[i]->Draw("P");
                legend->AddEntry(graphs[i].get(), Form("Run %d", runs[i].number), "lp");
            }
            legend->Draw();
            keep.push_back(std::move(legend));
            keep.push_back(std::move(frame));
            for (auto& g : graphs) keep.push_back(std::move(g));
        }
        canvas.Print(pdf.c_str());
    }

    // 4. A page per run
    for (size_t i = 0; i < runs.size(); i++) {
        auto& run = runs[i];
        canvas.Clear();
        auto title = std::make_unique<TLatex>(
            0.01, 0.975,
            Form("Run %d  %s  %s  %zu files  %s  %.2f h  %lld events  %lld alphas", run.number,
                 run.tag.c_str(), run.type.c_str(), run.files, Date(run.start).c_str(), run.seconds / 3600,
                 run.events, run.alphas));
        title->SetNDC();
        title->SetTextSize(0.022);
        title->Draw();
        // The pad of the panels, deleted by the canvas when it is cleared (as those of Divide)
        auto* pad = new TPad(Form("pad%zu", i), "", 0, 0, 1, 0.95);
        pad->SetBit(kCanDelete);
        pad->Draw();
        pad->cd();
        pad->Divide(3, 2);
        for (size_t d = 0; d < kDirections.size(); d++) {
            auto& direction = run.directions[d];
            pad->cd(1 + d);
            gPad->SetLeftMargin(0.14);
            gPad->SetRightMargin(0.14);
            direction.origin->SetTitle(Form("Origin, %s: %lld alphas, %.3g +- %.2g per hour;X (mm);Y (mm)",
                                            kDirections[d].second, direction.counts, direction.rate,
                                            direction.error));
            direction.origin->Draw("colz");
            DrawRing(keep);
        }
        pad->cd(3);
        gPad->SetLeftMargin(0.14);
        gPad->SetRightMargin(0.14);
        gPad->SetLogz();
        run.lengthEnergy->SetTitle("All the alphas;Length (mm);Energy (ADC)");
        run.lengthEnergy->Draw("colz");
        // Energy, length and angle of each direction
        const std::array<const char*, 3> xTitles = {"Energy (ADC)", "Length (mm)", "Angle (rad)"};
        for (size_t k = 0; k < xTitles.size(); k++) {
            pad->cd(4 + k);
            auto histogram = [k](Direction& direction) {
                if (k == 0) return direction.energy.get();
                return k == 1 ? direction.length.get() : direction.angle.get();
            };
            auto legend = std::make_unique<TLegend>(0.6, 0.75, 0.88, 0.88);
            double maximum = 0;
            for (auto& direction : run.directions) {
                maximum = std::max(maximum, histogram(direction)->GetMaximum());
            }
            for (size_t d = 0; d < kDirections.size(); d++) {
                TH1D* h = histogram(run.directions[d]);
                h->SetTitle("");
                h->SetMaximum(maximum > 0 ? 1.15 * maximum : 1);
                DrawHistogram(*h, xTitles[k], "Alphas", d == 0 ? kBlue + 1 : kRed + 1,
                              d == 0 ? "hist" : "hist same");
                legend->AddEntry(h, kDirections[d].second, "l");
            }
            legend->Draw();
            keep.push_back(std::move(legend));
        }
        canvas.cd();
        canvas.Print(pdf.c_str());
        keep.push_back(std::move(title));
    }
    canvas.Print((pdf + "]").c_str());
    std::printf("\n%s written\n", pdf.c_str());
}
