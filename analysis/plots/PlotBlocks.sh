#!/bin/bash
# Plots.yaml (TRestAnalysisPlot: origins, ends, spectra, length, angle, rate...) of each run of AlphaCAMM,
# the whole run and each block of consecutive events (5000 by default), to follow the evolution of the
# observables inside the runs. A block never takes events of two runs; the last events of a run join the
# block before them when they are less than half a block. The blocks are ranges of eventID (the events of
# the run sorted by eventID, a block every N of them: firstEvent and lastEvent of Plots.yaml).
# Usage, from any folder (rest-for-physics-toolkit set up), with the folder of the datasets of DataChain.sh
# (Dataset_Run<N>.root), the runs (each a run or a range first-last) and the events per block:
#   AlphaCAMM/analysis/plots/PlotBlocks.sh <datasets dir> "70-74" 5000 2>&1 | tee plotblocks.log
# Output in <datasets dir>/plots: Plots_Run<N>.pdf (the whole run), Plots_Run<N>_block<NN>.pdf (each block)
# and, if pdfunite is installed, Plots_Run<N>_all.pdf (the whole run, then its blocks, in one file); the
# log of each run in Plots_Run<N>.log.
# Environment variables (optional): PLOT_OPTIONS, options of Plots.yaml, e.g. the fiducial cut
#   PLOT_OPTIONS="--set fiducialRadius=80 --set minEnergy=2000" (plain numbers: mm and ADC).

usage="Usage: PlotBlocks.sh <datasets dir> <runs, e.g. \"70-74\"> [events per block]"
datasets=${1:?$usage}
runList=${2:?$usage}
blockEvents=${3:-5000}
options=${PLOT_OPTIONS:-}

config=$(realpath "${BASH_SOURCE[0]%/*}")
datasets=$(realpath "$datasets")
output=$datasets/plots
if ! [[ $blockEvents =~ ^[0-9]+$ ]] || [ "$blockEvents" -eq 0 ]; then
    echo "The events per block must be a positive number"
    exit 1
fi

# The runs given: each a number or a range first-last
runs=""
for item in $runList; do
    if [[ $item =~ ^([0-9]+)-([0-9]+)$ ]]; then
        for ((run = 10#${BASH_REMATCH[1]}; run <= 10#${BASH_REMATCH[2]}; run++)); do runs+="$run "; done
    elif [[ $item =~ ^[0-9]+$ ]]; then
        runs+="$((10#$item)) "
    else
        echo "Wrong run '$item': a number or a range first-last"
        exit 1
    fi
done
mkdir -p "$output"

for run in $runs; do
    file=$datasets/Dataset_Run$run.root
    if [ ! -f "$file" ]; then
        echo "# Run $run: no $file, skipped"
        continue
    fi
    log=$output/Plots_Run$run.log
    : > "$log"
    # The edges of the blocks: the eventID of the first event of each block, and the last eventID + 1
    edges=$(restRoot -l -b -q -e "
        ROOT::RDataFrame frame(\"AnalysisTree\", \"$file\");
        auto ids = *frame.Define(\"id\", \"(long long)eventID\").Take<long long>(\"id\");
        std::sort(ids.begin(), ids.end());
        const long long n = ids.size(), size = $blockEvents;
        long long blocks = n / size;
        if (n > 0 && (blocks == 0 || n % size >= (size + 1) / 2)) blocks++;
        std::cout << \"EDGES\";
        for (long long b = 0; b < blocks; b++) std::cout << \" \" << ids[b * size];
        if (n > 0) std::cout << \" \" << ids.back() + 1;
        std::cout << std::endl;" 2>>"$log" | sed -n 's/^EDGES//p')
    read -ra edge <<< "$edges"
    if [ "${#edge[@]}" -lt 2 ]; then
        echo "# Run $run: no events (or the dataset could not be read, see $log), skipped"
        continue
    fi
    nBlocks=$((${#edge[@]} - 1))
    echo "# Run $run: $nBlocks blocks of $blockEvents events, eventID ${edge[0]} to $((edge[nBlocks] - 1))"
    pages=("$output/Plots_Run$run.pdf")
    # shellcheck disable=SC2086
    if ! restManager --c "$config/Plots.yaml" --i "$file" $options --set preview=false \
        --set save="${pages[0]}" >>"$log" 2>&1; then
        echo "# Run $run: Plots.yaml failed, see $log"
        continue
    fi
    for ((b = 0; b < nBlocks; b++)); do
        page=$(printf "%s/Plots_Run%d_block%02d.pdf" "$output" "$run" $((b + 1)))
        # shellcheck disable=SC2086
        if restManager --c "$config/Plots.yaml" --i "$file" $options --set preview=false \
            --set firstEvent="${edge[b]}" --set lastEvent="${edge[b + 1]}" --set save="$page" \
            >>"$log" 2>&1; then
            pages+=("$page")
        else
            echo "# Run $run, block $((b + 1)) (eventID ${edge[b]}-${edge[b + 1]}): Plots.yaml failed," \
                "see $log"
        fi
    done
    if command -v pdfunite > /dev/null; then
        pdfunite "${pages[@]}" "$output/Plots_Run${run}_all.pdf" && echo "# $output/Plots_Run${run}_all.pdf"
    fi
done
