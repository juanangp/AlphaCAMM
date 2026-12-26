# AlphaCAMM

Simulation and analysis of AlphaCAMM, the Micromegas TPC measuring the alpha emission of material samples,
with [rest-for-physics-toolkit](https://github.com/rest-for-physics-toolkit/rest-framework), the new version
of REST-for-Physics. It replaces the rml files of [TREX-DM/AlphaCAMM](https://github.com/TREX-DM/AlphaCAMM)
(legacy REST-for-Physics), with the same layout without submodules: `geometry/`, `readouts/`, `simulations/`
and `analysis/`.

| File | Content |
|---|---|
| `geometry/setup.gdml` | Geometry with the sample (`geometry/currentSample*.xml`). |
| `geometry/setup_noSample.gdml` | Geometry without sample (calibrations). |
| `readouts/AlphaCAMM.yaml`, `AlphaCAMM.dec` | Micromegas readout and its decoding; `readouts/AlphaCAMM.root` is generated from them by `readouts/generate.sh` (committed). |
| `geometry/dimensions.xml` | Dimensions of the detector, common to both. |
| `geometry/geometry.gdml` | Vessel, gas, cathode and readout. |
| `geometry/samples/` | The samples, two files each (shape and material, placement), e.g. `viton.xml` and `viton_placement.xml`; `none.xml` without sample. |
| `geometry/currentSample.xml`, `currentSample_placement.xml` | Symbolic links to the files of the sample simulated (see Samples). |
| `simulations/Simulation.yaml` | restG4 simulation: single decay of `--set isotope=...` (e.g. Po210) at `--set source=...` (where it decays). |
| `simulations/Geant4ToRaw.yaml` | From the Geant4 events to raw signals, as the data (diffusion, shaping, electronics, noise). |
| `simulations/DriftResponse.yaml` | restGarfield: drift response in the electric field of the CST model (`--set drift=fieldMap` of `Geant4ToRaw.yaml`). |
| `simulations/AmplificationResponse.yaml` | restGarfield: amplification response in the CST field map of a unit cell of the microbulk (`--set amplification=fieldMap` of `Geant4ToRaw.yaml`). |
| `analysis/Analysis.yaml` | Alpha track analysis (track linearization and line analysis) of raw signals: data (`--set input=femdaq`, default) or simulation (`--set input=simulation`). |
| `analysis/DataChain.sh` | Analysis of the data run by run: every file with `Analysis.yaml`, a dataset per run and the summary (see Data chain). |
| `analysis/gainmap/GainMap_Run76.root` | Gain map of the readout (run 76), applied to the hits of the data by `Analysis.yaml` (committed; see Gain map). |
| `analysis/gainmap/GainMapDataSets.yaml`, `GainMap.yaml` | The datasets and the gain map of run 76 (`TRestDataSetGainMap`). |
| `analysis/datasets/DataSet.yaml` | Dataset of a run (`TRestDataSet`): the observables of the line analysis. |
| `analysis/datasets/DataChainSummary.C` | Summary of the runs: alphas of each direction, rates, spectra, origins, rate in time. |
| `analysis/datasets/AlphaEvolution.C` | Rate of the alphas (all and each direction, alphas/cm2/s over the fiducial area) against time in blocks of events of each run (runs on the upper axis, periods without data marked), fiducial cut to choose, linear or logarithmic rate axis. |
| `analysis/DAQViewer.yaml` | Event display of the data files of femclient (restDAQ). |
| `analysis/plots/Plots.yaml` | Plots of the track analysis: origin, end, spectra, length, angle and rate (simulation or data); fiducial cut and range of events as parameters. |
| `analysis/plots/PlotBlocks.sh` | `Plots.yaml` of each run, whole and in blocks of events (the evolution of the observables inside the runs). |
| `analysis/plots/CompareSim.yaml` | Reconstructed tracks of a simulation compared with the Geant4 truth. |

The materials and the transport tables of the gas (`ArIso.root`, medium `Ar98_iC4H10_2`) are those of
[rest-common-materials](https://github.com/rest-for-physics-toolkit/rest-common-materials) and
[rest-common-transport](https://github.com/rest-for-physics-toolkit/rest-common-transport), read by URL
(downloaded once and cached in `$REST_HOME/.rest/download`). The readout is `readouts/AlphaCAMM.root`
(committed; readout `AlphaCAMM_Readout`: 256 + 256 strips, 0.96 mm pitch), generated from
`readouts/AlphaCAMM.yaml` and its decoding `AlphaCAMM.dec` by
`AlphaCAMM/readouts/generate.sh 2>&1 | tee readouts.log` (again after a change of them).

The geometry is in the detector frame: the readout plane at z = 0 and the cathode at z = 90 mm, the
electrons drifting towards -z. In the laboratory the Micromegas is on top, so +z is downwards (`Downwards`
and `Angle` of the line analysis refer to the drift axis).

## Chain

The commands below are launched from the directory of the outputs, e.g. the parent of this repository (the
paths of the geometry are relative to the YAML, the outputs to the launch directory). The `.root` and `.log`
files are not committed (`.gitignore`).

Simulation (raw signals, as the data):

```bash
restG4 AlphaCAMM/simulations/Simulation.yaml 2>&1 | tee sim.log          # Run00001_Po210_sample_AlphaCAMM.root
restManager --c AlphaCAMM/simulations/Geant4ToRaw.yaml --i Run00001_Po210_sample_AlphaCAMM.root \
    2>&1 | tee raw.log                                                    # R00001_RAW_Po210_sample_AlphaCAMM.root
```

The drift of `Geant4ToRaw.yaml` is in the uniform `driftField` of the medium (Ar + 2% at 1.07 bar and 195
V/cm, the 222Rn runs 70 and 76), with the transverse diffusion and the velocity of run 76 (`transDiff` 0.074
sqrt(cm) and `driftVelocity` 28 mm/us; those of the medium 0.0675 and 29.8). With the field of
the CST model of the setup with its field shaper (the map `AlphaCAMMFSefield.txt`, an ASCII export of 171 MB
in the detector frame, is not in the repository), its drift response is computed once with restGarfield
(Garfield++ AvalancheMC from a grid of start points in the gas to 0.1 mm above the readout) and used with
`--set drift=fieldMap`:

```bash
curl -L -o ArIso.root https://github.com/rest-for-physics-toolkit/rest-common-transport/releases/download/v1.0/ArIso.root
restGarfield AlphaCAMM/simulations/DriftResponse.yaml --set fieldMap=<path>/AlphaCAMMFSefield.txt \
    --jobs 32 2>&1 | tee drift.log                                        # AlphaCAMM_drift.root
restManager --c AlphaCAMM/simulations/Geant4ToRaw.yaml --i Run00001_Po210_sample_AlphaCAMM.root \
    --set drift=fieldMap 2>&1 | tee raw_fieldmap.log
```

The output has the same name as with the uniform drift (rename the other one first). The start points cover
the readout channels plus a margin of 5 mm, at most `stepXY` (1.92 mm, 2 strips) apart in x and y and `stepZ`
(5 mm) in z, with `electrons` (1000) each: about 135 x 135 x 19 points, shared by the `--jobs` processes
(restGarfield prints the time per electron at the end, to plan another grid). These parameters of `DriftResponse.yaml`
set the time of restGarfield; a coarse grid for a first test: `--set "stepXY=20 mm" --set "stepZ=30 mm"
--set electrons=50`. restGarfield prints the ranges and nodes of the grid; an existing `AlphaCAMM_drift.root`
is not computed again (delete it). What the field does to the electrons (survival, distortion of the arrival on the
readout, drift time and spread, by start point): `restRoot` and
`REST_Garfield_DrawDriftResponse("AlphaCAMM_drift.root")` (the layer at the cathode; a second argument, e.g.
45, for another z).

The map has 139.5 V/cm along the axis (drift 1500 V, the open-loop runs; the comparisons below with the
uniform drift at 140 V/cm and Ar + 1%, the medium of `Geant4ToRaw.yaml` then); the
conductors of the field shaper (rings at z = 30 and 60 mm, r = 174-183 mm) have the field 0 and stop the
electrons. Compared event by event with the uniform drift (Rn222 in the gas, median by the true radius of
the alpha start), the field pushes the reconstructed start outwards: +0.1 mm at r < 40 mm, +0.7 mm at 40-80,
+2 mm at 80-100, +3.7 mm at 100-120; the charge reaches the readout (+-123 mm) whole below r = 110 mm, 96 %
at 110-120 mm, 81 % at 120-130 and 55 % above 140 (events with signal: 5649 of 6693); tracks about 1 mm
longer. Without the field shaper (an earlier CST model, 195 V/cm) the shifts were about twice these.

The amplification of `Geant4ToRaw.yaml` is the resolution of the data (smearing, 20 % FWHM at 6 keV). With the
CST field map of a unit cell of the microbulk (the exports `<maps>_E_fine.txt`, `<maps>_D_fine.txt` of the
kapton and `<maps>_E_coarse.txt`, not in the repository), its amplification response is computed once with
restGarfield (Garfield++ AvalancheMicroscopic of electrons started at random over the cell 0.1 mm above the
mesh, the boundary of the drift response) and used with `--set amplification=fieldMap`: each electron
reaches the anode with the transparency of the mesh and is multiplied by an avalanche size of the response
(gain and its fluctuations instead of the resolution), and is delayed by its time to the anode:

```bash
restGarfield AlphaCAMM/simulations/AmplificationResponse.yaml --set maps=<path>/pixel_mesh320 \
    --jobs 64 2>&1 | tee amplification.log                                # AlphaCAMM_amplification.root
restManager --c AlphaCAMM/simulations/Geant4ToRaw.yaml --i Run00001_Po210_sample_AlphaCAMM.root \
    --set drift=fieldMap --set amplification=fieldMap 2>&1 | tee raw_fieldmap_amp.log
```

The only cell exported is that of the TREX-DM microbulk (the same geometry: 675 um period, 50 um gap) with the
mesh at 320 V; with Penning transfer 0.3 and the start at 0.1 mm, 50000 avalanches (200 s with 64 jobs) give a
transparency of 0.805 (the losses on the mesh), a mean gain of 2157 and theta 1.65. The map of the cell (10 x
10 bins, 500 primaries each, applied in the pixel of each hit) has a transparency from 0.54-0.64 in the
corners (the solid mesh around the holes) and 0.7-0.8 along the edges to 0.83-0.87 in the centre (+-0.02), and
a gain flat within its statistics (rms of the factors of the bins 3.0 %, statistical 3.1 %). The energy of the
hits is multiplied by the gain, so the `gain` of `signalToRaw` with the field map is 11.8 (the uniform one)
/ (gain x transparency), to be computed again for another response. The operating voltage of AlphaCAMM needs
its own export. With both field maps (Rn222 in the gas), the events with signal are those of the drift map
alone (5649), the reconstructed energy of the alphas below r = 80 mm keeps its scale (within 0.1 %) and width
(2.5 %: at MeV the gain fluctuations are negligible, the width is that of the reconstruction), and the
trigger is 0.044 us later (the time from the boundary plane to the anode).

Analysis and plots of the simulation and of the data (a FEMDAQ file of the DAQ: restManager reads one file,
no wildcards in `--i`; every file of the runs with `analysis/DataChain.sh`, see Data chain):

```bash
restManager --c AlphaCAMM/analysis/Analysis.yaml --i R00001_RAW_Po210_sample_AlphaCAMM.root \
    --set input=simulation 2>&1 | tee ana.log                       # R00001_ANA_Po210_sample_AlphaCAMM.root
restManager --c AlphaCAMM/analysis/Analysis.yaml --i Run00052_OpenLoopRings_AlphaCAMM_Background_001.root \
    2>&1 | tee ana_data.log                # data: R00052_001_ANA_OpenLoopRings_AlphaCAMM_Background.root
restManager --c AlphaCAMM/analysis/plots/Plots.yaml --i R00001_ANA_Po210_sample_AlphaCAMM.root
restManager --c AlphaCAMM/analysis/plots/CompareSim.yaml --i R00001_ANA_Po210_sample_AlphaCAMM.root   # simulation only
```

The analysis copies the observables of its input to its analysis tree: those of the Geant4 truth of a
simulation (`g4Ana_*`), compared with the reconstruction by `CompareSim.yaml`.

The data are zero suppressed by the DAQ: each signal keeps only the points of its windows over threshold (a
few points before and after them), the others are 0, and its baseline (~200-250 ADC, different for each
channel) is not subtracted. With `input=femdaq` the analysis subtracts the first point of each signal (the
baseline) from its other points (`TRestRawZeroSupressionToRawProcess`), recovers the saturated pulses and
keeps the points over `threshold` (50 ADC, `--set threshold=...`: the DAQ cuts the pulses ~50 ADC over the
baseline). The simulation has whole signals with their baseline and noise: the analysis subtracts a constant
baseline from each signal (`TRestRawBaseLineCorrectionProcess` over the whole signal, as the pedestal of the
DAQ) and keeps the points over the same `threshold`. The legacy cut of the simulation (the points over a
number of sigmas of the noise of each signal) kept only the strips over ~24 sigmas (~400 ADC): narrower
tracks, fewer strips and less energy than the data. Both continue with the same processes of the tracks.

Tuned parameters, to be tuned together (a change of one needs the others again), on the 222Rn run 76 (closed
loop, 1070 mbar, 195 V/cm):

| Parameter | Value | Where | Tuned with |
|---|---|---|---|
| `sampling` | 20 ns | `rawToSignal` of `analysis/Analysis.yaml`, `signalToRaw` of `simulations/Geant4ToRaw.yaml` | the clock of the FEMDAQ (`sca wck 0x2`: 100 MHz / 2) |
| `shapingTime` (shaperSin) | 200 ns | parameter of `simulations/Geant4ToRaw.yaml` (`signalShaping`) | width, rise time and peak delays of the strips of the vertical alphas |
| `triggerDelay` | 2.3 us | `signalToRaw` of `simulations/Geant4ToRaw.yaml` | first pulses at ~2.7 us (sample ~134), as in the data |
| `gasPressure` | 1.07 bar | parameter of `simulations/Simulation.yaml`, constant of `geometry/dimensions.xml` (density of the gas of `geometry.gdml`) | the pressure of the run (the range of the alphas: the lengths of the inclined tracks) |
| `driftVelocity` | 28 mm/us | parameter of `simulations/Geant4ToRaw.yaml` (`eDiff`, drift uniform) | length of the vertical alphas with the `recoDriftVelocity` of the data (the time scale of run 76, see below) |
| `transDiff` | 0.074 sqrt(cm) | parameter of `simulations/Geant4ToRaw.yaml` (`eDiff`, drift uniform) | transverse width of the vertical alphas (Rn222 up, Po218 lines at Z ~33 and ~59 mm) |
| `gain` | 11.8 | `signalToRaw` of `simulations/Geant4ToRaw.yaml` | 74.8 ADC/keV of the 222Rn line at the start of run 76 (energies corrected with its gain map) |
| `constantTerm` | 10.5 % FWHM | parameter of `simulations/Geant4ToRaw.yaml` (`smearing`, amplification uniform) | width of the 222Rn line towards the cathode with \|cos\| > 0.5 and of the vertical ones (data corrected with the gain map and in time; see below) |
| `recoDriftVelocity` | 24 mm/us | parameter of `analysis/Analysis.yaml` (`timeProjection`) | length of the alphas independent of the polar angle (run 70; other runs in the table below) |
| `intWindow` | 40 ns | parameter of `analysis/Analysis.yaml` (`signalToHits`) | Z step of the hits (`intWindow` * `recoDriftVelocity` = 1 mm) about the strip pitch (0.96 mm), below `clusterDistance` (3 mm) |
| `gainMap` | `analysis/gainmap/GainMap_Run76.root` | parameter of `analysis/Analysis.yaml` (`trackGainMap`, data only) | the vertical alphas of run 76 (see Gain map) |
| `hitThreshold` | 100 ADC | parameter of `analysis/Analysis.yaml` (`signalToHits`) | 300 for the 241Am source runs: the strips at the source have slow tails (~3 us) that gave hits beyond the cathode |

The reconstruction velocity is tuned so that the length of the alphas of an isotropic source does not depend
on their polar angle. Each strip gives hits along its whole shaped pulse, a false extent in Z (~3-4 mm, the
130-150 ns of the pulses over the threshold): 24 mm/us in runs 70 and 76 (closed loop, 195 V/cm) and in their
simulation, 29 mm/us in run 59 (open loop, 139 V/cm). With a fit of the Z extent of the 222Rn line against its
XY extent, dZ = a * sqrt(R^2 - dXY^2) + b, the time scale of the data is that of a drift of ~28 mm/us, 5 %
below the Ar + 2% tables (29.2 mm/us; 29.8 in the medium): the `driftVelocity` of the simulation. With the
gas of the simulation at 1 bar (the range of the alphas 7 % longer) the drift of the medium gave the same
lengths of the vertical alphas, and the inclined ones were 2 mm longer than in the data. The clock of the
FEMDAQ is 20 ns
(`sca wck 0x2` in its configuration: 100 MHz / 2): the analysis had a sampling of 40 ns before 2026-12-23,
with half these velocities and `intWindow` 80 ns (the same hits and Z; the times twice), which looked like a
drift at half the velocity of the tables.

Simulation (`Geant4ToRaw.yaml`) against run 76 (the data without the 15-18 % of events whose pulses start
before the baseline window of `rawAna`), vertical alphas (extent in XY < 12 mm), Rn222 up / Po218 down / Po214
down (the last two from the cathode): `MaxPeakTimeDelay` 60/69/107 against 63/69/107, `MaxTrackSigmaZ`
10.2/11.6/17.0 mm against 10.0/10.7/16.1, length 37.1/40.7/56.8 mm against 37.6/39.2/55.0, energy relative to
the 222Rn line 1.004/0.976 against 0.942/0.931 (74.5 ADC/keV against 74.8 at the start of the run). Median
length of the 222Rn line up against \|cos\| 1 / 0.8 / 0.6 / 0.4 / 0.15: 37.4/38.3/39.1/39.6/39.8 mm against
38.0/38.6/39.6/40.2/39.9. Transverse width (mean sigma of the main tracks XZ and YZ) of the 222Rn line up
with an extent in XY < 5 / 8 mm: 1.68/1.89 mm against 1.70/1.94, and Po218 at Z ~33 / ~59 mm 1.72/~2.0
against 1.76/1.98. Not tuned: the strips per event with a maximum over 100 ADC (19.7/21.6 against 18.6/20.8:
with the width of the data, ~1 strip more, not a diffusion), the strip width of `rawAna` (29/36/41 samples
against 25/27/36; not comparable: the simulation measured with the legacy thresholds, the data after the cut
of the DAQ) and the energy of the alphas from the cathode (4-5 % lower in the data).

The resolution of the smearing (20 % FWHM at 6 keV) is 0.66 % at 5.5 MeV: without more, the simulated widths
are those of the reconstruction. The residuals of the gain map and of the time correction of the data are a
resolution independent of the energy, `constantTerm`, added in quadrature. The 68 % widths do not add in
quadrature (a narrow core with tails), so it is tuned with a scan (200000 decays of 222Rn; 68 % half widths of
the 222Rn line towards the cathode, origin in r < 100 mm, for |cos| > 0.9 / 0.5-0.9 and the vertical alphas,
extent in XY < 12 mm): 8 / 10 / 11 / 12 % FWHM give 3.6/3.8/4.1, 4.4/4.8/4.9, 5.2/5.3/5.4 and 5.4/5.7/5.7 %
against 4.7/5.1/4.9 % in run 76 (the gain map and the linear time correction applied): 10.5 % (4.8/5.0/5.3 %).
The horizontal alphas (|cos| < 0.5: 5.3 % against 6.5 %; their median is 6 % below the vertical in the data,
0.7 % above in the simulation) are an effect of the angle not modelled. The lines of the cathode are also
wider in the data (Po218/Po214 down 7.1/8.5 % against 5.0/5.8 %): the surface, not the gain.

Velocities of the 241Am runs (open loop, `hitThreshold` 300; field = (drift - mesh voltage) / 9 cm). The
false extent in Z grows with the gain: at the same field, a higher mesh voltage gives a lower velocity (runs
61-63), so these values hold for the reconstruction of `analysis/Analysis.yaml`, not as drift velocities of
the gas. Runs 60-65 by the isotropy of the length (about 41 mm, the range of run 70); run 67 by the length of
the tracks along the drift axis (|cos| > 0.98), that of run 64 (same field / pressure and gain) scaled by the
pressure (1070/1250): 28 mm/us, the value of run 64, gives tracks 7 % too long, so the drift was slower than
the reduced field predicts (gas or real conditions, to be checked). Run 68 (Teflon sample, without
the source, `hitThreshold` 100): the 222Rn emanated by the sample decays in the gas, isotropic, so the
tracks along the drift axis (|cos| > 0.9) must have the length of those across it (|cos| < 0.2, about 37 mm,
independent of the velocity), main line 3.5-5.5e5 ADC; the same method gives 24.4 mm/us in run 70, its 24
mm/us. Run 60 with `hitThreshold` 100 cannot give it (21.2 mm/us, the slow tails of the strips at the source).

| Run | Mesh (V) | Drift (V) | Pressure (mbar) | Field (V/cm) | Peak (ADC) | `recoDriftVelocity` (mm/us) |
|---|---|---|---|---|---|---|
| 59 | 245 | 1500 | 1070 | 139 | 4.5e5 | 29 |
| 60 | 245 | 1500 | 1070 | 139 | 3.7e5 | 30 |
| 61 | 235 | 1500 | 1070 | 141 | 2.5e5 | 31.4 |
| 62 | 250 | 1500 | 1070 | 139 | 4.3e5 | 29 |
| 63 | 253 | 1500 | 1070 | 139 | 4.7e5 | 27.8 |
| 64 | 245 | 1300 | 1070 | 117 | 3.5e5 | 27.8 |
| 65 | 245 | 1100 | 1070 | 95 | 3.3e5 | 24.6 |
| 67 | 253 | 1500 | 1250 | 139 | 3.5e5 | 25.8 |
| 68 | 245 | 1500 | 1070 | 139 | 4.5e5 | 24.4 (`hitThreshold` 100) |

Runs 54-58 (open loop, before the 241Am runs) are analysed with the parameters of run 59 (`hitThreshold`
300, 29 mm/us); runs 70-71 (closed loop, 222Rn) with the defaults of `analysis/Analysis.yaml`
(`hitThreshold` 100, 24 mm/us). Runs 66 (almost empty) and 69 (test) are not analysed.

Both pipelines store every event of the chain (`outputEventStorage` and `inputEventStorage`), for the event
display; with `false` the files keep only the last event and are much smaller.

Event display of the data, while it is taken or afterwards: `restRoot` and
`REST_DAQViewer("AlphaCAMM/analysis/DAQViewer.yaml", "Run00012_..._000.root")`.

## Data chain

`analysis/DataChain.sh` analyses the data run by run (each run on its own: a background or a sample), from
any folder, with the folder of the FEMDAQ files, the output folder, the runs (numbers or ranges first-last,
separated by spaces; a run without files is skipped) and the number of files analysed at a time:

```bash
AlphaCAMM/analysis/DataChain.sh <data dir> <output dir> "49 51-52" 16 2>&1 | tee chain.log
DRY_RUN=1 AlphaCAMM/analysis/DataChain.sh <data dir> <output dir> "49 51-52" 2>&1 | tee dryrun.log  # commands
```

1. Every file `Run<run>_<tag>_AlphaCAMM_<type>_<subrun>.root` of the runs through `analysis/Analysis.yaml`,
   in `<output dir>/<run>`. A file is marked as done (`<output>.done`) when its restManager ends without
   error and is skipped when the script is launched again (delete the `.done` to analyse it again). The
   logs are in `<output dir>/logs`.
2. A dataset per run, `<output dir>/datasets/Dataset_Run<run>_Uncorrected.root`
   (`analysis/datasets/DataSet.yaml`), its gain corrected in time (`analysis/datasets/TimeCorrection.yaml`,
   see Gain map) in `Dataset_Run<run>.root`, and the summary of the runs
   (`analysis/datasets/DataChainSummary.C`, with the corrected energy): the table in `logs/summary.log` and
   `datasets/DataChainSummary.pdf`. A run whose dataset fails (log `logs/dataset_Run<run>.log`) is left out
   of the summary. A run whose correction fails (e.g. without the line of Rn222, log
   `logs/timeCorrection_Run<run>.log`) has a copy of its dataset without it, and the summary takes its
   `tckLineAna_Energy` (the last column of the table says which energy).

`STEP=files` or `STEP=datasets` runs only one of the steps, `ANALYSIS_OPTIONS="--set threshold=20"` passes
options to `Analysis.yaml`, `GAIN_MAP=<file>` another gain map (`analysis/gainmap/GainMap_Run76.root` by
default, see Gain map). To analyse the runs again (e.g. after a change of the parameters), a new output
folder, or the `.done` of the files deleted.

The runs with other parameters (the table of velocities above) are analysed apart with `STEP=files`, then
the datasets of all of them together; e.g. runs 54-59, 62 and 70-71:

```bash
STEP=files ANALYSIS_OPTIONS="--set hitThreshold=300 --set recoDriftVelocity=29mm/us" \
    AlphaCAMM/analysis/DataChain.sh <data dir> <output dir> "54-59 62" 2>&1 | tee chain_54_59_62.log
STEP=files AlphaCAMM/analysis/DataChain.sh <data dir> <output dir> "70-71" 2>&1 | tee chain_70_71.log
STEP=datasets AlphaCAMM/analysis/DataChain.sh <data dir> <output dir> "54-59 62 70-71" 2>&1 \
    | tee chain_datasets.log
```

All the runs, each group with its parameters (the table of velocities), several groups at a time with fewer
files each (FEMDAQ files are read in one thread):

```bash
set -o pipefail
printf '%s\n' \
    "54-59 62|--set hitThreshold=300 --set recoDriftVelocity=29mm/us" \
    "60|--set hitThreshold=300 --set recoDriftVelocity=30mm/us" \
    "61|--set hitThreshold=300 --set recoDriftVelocity=31.4mm/us" \
    "63-64|--set hitThreshold=300 --set recoDriftVelocity=27.8mm/us" \
    "65|--set hitThreshold=300 --set recoDriftVelocity=24.6mm/us" \
    "67|--set hitThreshold=300 --set recoDriftVelocity=25.8mm/us" \
    "68|--set recoDriftVelocity=24.4mm/us" \
    "70-74 76|" | {
    while IFS='|' read -r runs options; do
        STEP=files ANALYSIS_OPTIONS="$options" AlphaCAMM/analysis/DataChain.sh <data dir> <output dir> \
            "$runs" 8 2>&1 | tee "chain_${runs// /_}.log" &
    done
    wait          # in the same subshell as the loop (a pipe), so the datasets start when all have ended
}
STEP=datasets AlphaCAMM/analysis/DataChain.sh <data dir> <output dir> "54-65 67-68 70-74 76" 2>&1 \
    | tee chain_datasets.log
```

Do not rebuild or reinstall rest-for-physics-toolkit while the chain runs: each restManager loads the
installation of its start. The run type `241Am_Calibration` (with "_") is read from the input name since
rest-for-physics-toolkit 1b2e44d (the experiment is written in the `inputFormat` of `Analysis.yaml`).

The summary can be made again alone, in the folder of the datasets, of some runs or of all those of the
folder (without the second argument):

```bash
restRoot -l -b -q -e '.x <path>/AlphaCAMM/analysis/datasets/DataChainSummary.C+(".", "49 51 52")' \
    2>&1 | tee summary.log
```

The evolution of the alphas inside the runs: each run split in blocks of consecutive events (5000 by
default; a block never takes events of two runs, the last events of a run join the block before them when
they are less than half a block). `analysis/datasets/AlphaEvolution.C`, in the folder of the datasets, gives
the rate of all the alphas (All, as the rate of `analysis/plots/Plots.yaml`, the unknown direction
included) and of each direction against time, in alphas/cm2/s over the fiducial area (pi r^2), all the runs
(their numbers on the upper axis), a point per block, the periods without data shaded ("No data": between
the runs, or more than the maximum gap in minutes between two events, not counted in the time of the
blocks), and a table of the blocks; with a fiducial radius (mm) and a minimum energy (ADC) to choose (by
default 100 mm and 1000 ADC, as `analysis/plots/Plots.yaml`). The last two arguments are the output file
and a logarithmic rate axis (`false` by default):

```bash
restRoot -l -b -q -e \
    '.x <path>/AlphaCAMM/analysis/datasets/AlphaEvolution.C+(".", "70 71 72 73 74", 5000, 100, 1000, 30)' \
    2>&1 | tee evolution.log
macro=<path>/AlphaCAMM/analysis/datasets/AlphaEvolution.C
restRoot -l -b -q -e ".x $macro+(\".\", \"70 71 72 73 74\", 5000, 100, 1000, 30, \"AlphaEvolution_log.pdf\", true)" \
    2>&1 | tee evolution_log.log
```

`analysis/plots/PlotBlocks.sh` draws `Plots.yaml` (origins, ends, spectra, length, angle, rate) of each run
and of each of its blocks (ranges of eventID, the parameters `firstEvent` and `lastEvent`), in
`<datasets dir>/plots`: `Plots_Run<N>.pdf`, `Plots_Run<N>_block<NN>.pdf` and, with pdfunite,
`Plots_Run<N>_all.pdf` (the run, then its blocks), with the plots made at a time (8 by default: each
restManager reads the whole dataset of its run) and the fiducial cut with `PLOT_OPTIONS` (plain numbers):

```bash
PLOT_OPTIONS="--set fiducialRadius=80" AlphaCAMM/analysis/plots/PlotBlocks.sh <datasets dir> "70-74" 5000 16 \
    2>&1 | tee plotblocks.log
```

`Plots.yaml` alone takes the same parameters, e.g. `--set fiducialRadius=80 --set minEnergy=2000`,
`--set firstEvent=5000 --set lastEvent=10000`, `--set preview=false --set save=Plots.pdf`.

The alphas are the tracks of the line analysis with the cuts of `analysis/plots/Plots.yaml` (origin in r <
100 mm, energy over 1000 ADC), split by `tckLineAna_Downwards`: downwards (the origin farther from the
readout than the end, e.g. from the cathode or the sample on it) and upwards (towards the cathode, e.g. from
the readout). For each run the table gives its files, start, hours, events, and the alphas of each direction
with their rate per hour and its statistical error; the PDF has the rate of each run, the spectra of all the
runs (rate per bin), the rate against time and a page per run (origins with the fiducial ring, energy,
length, angle, length against energy).

## Gain map

The energy resolution of the data is dominated by the gain of the Micromegas: +-20 % between regions of the
readout (a step of 20 % from Y = -6 to +6 mm), and in run 76 a fall of 17 % in the 67 h of the run (the line
of Rn222; 12.5 % with a time constant of 23.9 h fitted on the line of Po218, see below).
`analysis/Analysis.yaml` corrects the energy of each hit of the data with the gain map of the readout
(`TRestTrackGainMapProcess`, `gainMap`): the calibration of the segment at its position relative to that of
the whole readout, the missing coordinate of each strip from the main track of the other projection (an alpha
crosses regions of different gain). The energies keep the scale of the whole readout (ADC); the simulation has
a uniform gain.

The fall in time is corrected in the datasets of the Data chain (`analysis/datasets/TimeCorrection.yaml`,
`TRestDataSetTimeCorrection`): the position of the line of Rn222 (35-40 mm) of the alphas towards the cathode
(`Downwards == -1`) of any angle (the gain map applied) with their origin in r < 100 mm, a gaussian fit in
blocks of 2000 alphas in time (in a window of +-1.5 sigma that follows the line), and the energy of each event
scaled to that of the first block, the start of the run, with the position at its time interpolated linearly
between the blocks: `timeCorrection_Energy` (and `timeCorrection_Factor`). Rn222 decays in the gas: one
population. The downward alphas are not used (the Po218 from the cathode are 37-42 mm long and 4 % above
Rn222), nor the lines of the surfaces (Po218 4.7 % lower from the cathode than from the Micromegas, in
proportions that change along the run). The spectra of the blocks and the position against time (`drift`) are
in `RESTDataSetStore/TRestDataSetTimeCorrection/timeCorrection` of `Dataset_Run<run>.root`; the log gives the
range of the position relative to the first block. `analysis/plots/Plots.yaml` and
`analysis/datasets/AlphaEvolution.C` keep `tckLineAna_Energy` (the evolution of the gain).

Results (2026-12-24, the gain map applied; 68 % half widths of the vertical alphas, whole runs, before ->
after the correction; the range of the position of the line relative to the first block):

| Run | Blocks | Position | Rn222 up | Po218 up | Po214 up | Po218 down | Po214 down |
|---|---|---|---|---|---|---|---|
| 70 | 5 | 0.90-1 | 6.9 -> 5.6 % | 7.3 -> 6.8 % | 7.4 -> 7.1 % | 9.2 -> 8.9 % | 11.8 -> 12.0 % |
| 71 | 6 | 0.95-1 | 5.2 -> 5.0 % | 7.4 -> 7.0 % | 5.6 -> 5.0 % | 7.9 -> 7.5 % | 10.2 -> 10.1 % |
| 72 | 3 | 0.94-1 | 5.2 -> 4.7 % | 5.9 -> 4.8 % | 7.2 -> 5.9 % | 7.4 -> 7.3 % | 9.2 -> 8.6 % |
| 73 | 1 | - | (10 alphas) | 10.1 % | 12.0 % | 9.4 % | 10.3 % |
| 74 | 24 | 0.86-1.20 | 12.9 -> 11.9 % | 16.4 -> 12.6 % | 12.8 -> 12.7 % | 13.7 -> 12.9 % | 13.3 -> 12.9 % |
| 76 | 188 | 0.83-1 | 7.1 -> 4.9 % | 8.2 -> 7.0 % | 8.0 -> 6.5 % | 8.5 -> 7.1 % | 9.4 -> 8.5 % |
| 77 | 4 | 1-1.09 | 5.6 -> 4.4 % | 7.5 -> 7.4 % | 6.5 -> 6.0 % | 7.3 -> 6.6 % | 7.6 -> 7.1 % |

In run 76 the corrected median of Rn222 is flat within 0.5 % over the 67 h (12 bins of 5.6 h), for every
angle: the tracks with |cos| < 0.5 are 6 % below the vertical ones, but by the same amount all along the run.
Limits, not corrected:

- Po218 rises by 2.2-2.7 % over run 76 relative to Rn222, in both directions, and Po214 does not: an effect of
  the Po218 line (surfaces, or the tracks taken by its length window), not of the gain; its line is too close
  to that of Rn222 to separate them better.
- Run 74 (zeolite) stays at 12-13 % after the correction: the gas degrades very fast (a very low rate in its
  first 14 h, one block, then a jump of the gain of 20 %). In run 73 there is too little Rn222 for more than
  one block (no correction).
- Before the mean time of the first block (and after that of the last) the position is constant, not
  extrapolated: in a run whose gain falls fast at the start (run 70: -10 % in 1.9 h) the first minutes stay
  1.3 % high.

`analysis/gainmap/GainMap_Run76.root` is the map of the 222Rn run 76 (closed loop, 3.3e6 events): segments of
15 mm, calibrated with the vertical alphas (|cos| > 0.9) from the Micromegas towards the cathode
(`Downwards == -1`), whose energy is deposited near a point of the readout, of the three lines separated by
their length (Rn222 35-40 mm, Po218 41-45.5 mm, Po214 55-61 mm; 7.50e4, 7.48e4 and 7.43e4 ADC/MeV at the
start of the run, linear within 1 %), scaled to the Rn222 line, the energy corrected for the fall in time.
The position of the line in each segment is its median (robust with 50-300 alphas, where the fits
fluctuate); the segments with fewer than 50 alphas (48 of 256, at the edges) have the mean calibration of
their valid neighbours (37) or that of the whole readout. Applied to the alphas of run 76 (68 % half widths,
per event: Rn222 / Po218 / Po214 upwards 5.4 / 7.2 / 6.9 %, Po218 / Po214 downwards 7.4 / 8.7 %, against 6.1
/ 8.0 / 8.0 / 7.8 / 9.3 % with segments of 30 mm and fits); per hit 0.2-0.7 points better than per event, the
most for the inclined tracks. Measured and applied on the same run: the improvement on other runs is to be
checked.

The map of run 76, from the folder of its dataset (`Dataset_Run76.root` of the Data chain, analysed without
gain map: before 2026-12-23, with sampling 40 ns, the same hits and tracks):

```bash
set -o pipefail
gm=<path>/AlphaCAMM/analysis/gainmap
restManager --c $gm/GainMapDataSets.yaml --set sample=lines --i Dataset_Run76.root \
    --o Dataset_Run76_Lines.root 2>&1 | tee dataset_lines.log &&
restManager --c $gm/GainMap.yaml --o $gm/GainMap_Run76.root 2>&1 | tee gainmap.log    # and GainMap_Run76.pdf
```

## Sources

`simulations/Simulation.yaml` has two independent parameters, in its `parameters` section (the commands of
this section are written as launched from `simulations/`; from the parent of the repository the file is
`AlphaCAMM/simulations/Simulation.yaml`):

```yaml
parameters:
  isotope: "Po210"   # the isotope that decays (Geant4 name of the ion)
  source: "sample"   # where it decays, and the geometry
```

`--set name=value` changes one of them for that execution only (the file is not modified). It can be given
several times, one per parameter; a parameter not given keeps its value of the file. The name must be one of
`parameters` and `source` one of the table below, otherwise restG4 stops with an error. The run tag, and so
the output file name, is `<isotope>_<source>`:

| Command | isotope | source | Output |
|---|---|---|---|
| `restG4 Simulation.yaml` | Po210 | sample | `Run00001_Po210_sample_AlphaCAMM.root` |
| `restG4 Simulation.yaml --set isotope=Po218` | Po218 | sample | `Run00001_Po218_sample_AlphaCAMM.root` |
| `restG4 Simulation.yaml --set source=gas` | Po210 | gas | `Run00001_Po210_gas_AlphaCAMM.root` |
| `restG4 Simulation.yaml --set isotope=Rn222 --set source=gas` | Rn222 | gas | `Run00001_Rn222_gas_AlphaCAMM.root` |
| `restG4 Simulation.yaml --set isotope=Am241 --set source=calibration` | Am241 | calibration | `Run00001_Am241_calibration_AlphaCAMM.root` |
| `restG4 Simulation.yaml --set isotope=Po210 --set source=calibration` | Po210 | calibration | `Run00001_Po210_calibration_AlphaCAMM.root` |
| `restG4 Simulation.yaml --set source=cathode` | Po210 | cathode | `Run00001_Po210_cathode_AlphaCAMM.root` |

`-n` changes the number of events (`nEvents`, 10000 in the file), e.g.
`restG4 Simulation.yaml --set isotope=Am241 --set source=calibration -n 100000 2>&1 | tee sim_Am241.log`. The
same `--set` works in every executable (restManager, restGarfield...) for the parameters of its own YAML;
`Geant4ToRaw.yaml` reads the file given with `--i`, so it needs no `--set` (`Analysis.yaml` only
`--set input=simulation`):

```bash
restManager --c Geant4ToRaw.yaml --i Run00001_Am241_calibration_AlphaCAMM.root   # R00001_RAW_Am241_calibration_AlphaCAMM.root
```

Inside `Simulation.yaml`, `${PARAM:isotope}` and `${PARAM:source}` are replaced by the values, and each
`select` block keeps the case named by the value (`default` if none matches).

Each event is a single decay of the isotope, at rest (`fullChain: false`: its daughter does not decay):
Geant4 gives its products (the alpha, the recoil nucleus, gammas and conversion electrons) with their
energies and branching ratios. `isotope` is the Geant4 name of the ion (element and mass number), so any
isotope can be simulated, e.g.:

| `isotope` | Main alpha |
|---|---|
| `Po210` (default) | 5.3 MeV |
| `Rn222` | 5.5 MeV |
| `Am241` | 5.5 MeV (and a gamma of 60 keV) |
| `Po218` | 6.0 MeV |
| `Po214` | 7.7 MeV |

| `source` | Where the isotope decays (uniformly) | Geometry |
|---|---|---|
| `sample` (default) | in the emitting layer of the sample (volume `source`) | `setup.gdml` |
| `gas` | in the volume of the gas | `setup_noSample.gdml` |
| `calibration` | in the calibration source (e.g. Am241): a disk of 5 mm diameter at the centre of the cathode, 1 um below it (to change it, edit the case `calibration`) | `setup_noSample.gdml` |
| `cathode` | on the surface of the cathode facing the gas (e.g. its contamination): the whole cathode, a disk of 376 mm diameter (copper, 5 mm thick, z = 90 to 95 mm), 1 um below it | `setup_noSample.gdml` |

The legacy simulations: `241AmFromSource.rml` is `--set isotope=Am241 --set source=calibration`, `222RnFromGas.rml`
is `--set isotope=Rn222 --set source=gas` and the Po210 from the sample is the default.

Only `sample` includes the sample in the geometry. The legacy Po218 and Po214 from the mylar have no place:
the geometry has no mylar (they can be simulated from the gas or the calibration source).

## Samples

Each sample has two files in `geometry/samples/`: `<name>.xml` (its solids and volumes, with the solid of
the gas) and `<name>_placement.xml` (where it is placed). The sample simulated is chosen with two symbolic
links of `geometry/`, read by `setup.gdml`:

```
geometry/
├── setup.gdml                    reads currentSample.xml and currentSample_placement.xml
├── currentSample.xml             -> samples/viton.xml               (symbolic link)
├── currentSample_placement.xml   -> samples/viton_placement.xml     (symbolic link)
└── samples/
    ├── viton.xml
    ├── viton_placement.xml
    ├── none.xml                  (no sample: used by setup_noSample.gdml)
    └── none_placement.xml
```

To simulate another sample, e.g. `teflon`, point both links to its files and check them:

```bash
cd geometry
ln -sf samples/teflon.xml currentSample.xml
ln -sf samples/teflon_placement.xml currentSample_placement.xml
ls -l currentSample*                   # both -> samples/teflon...
```

`Simulation.yaml` does not change, and the output file keeps the geometry simulated, with the sample. The
links are committed: commit their change only to change the default sample of the repository. On Windows,
git must be configured to create symbolic links (`core.symlinks`).

A new sample, copying `samples/viton.xml` and `samples/viton_placement.xml`:

- `<name>.xml` defines the solid of the gas, `gasSolid` (with the hole of the sample: the sample is not
  nested in the gas; `none.xml` defines only the whole gas), and the solids, volumes and constants of the
  sample. `viton.xml` (a Viton ring of radii 30 to 100 mm, 5 mm thick) has `sample_thickness` and
  `source_thickness`, the body `sampleVolume` and the emitting layer `sourceVolume`, whose physical volume
  must be named `source` (the generator of the source `sample`).
- `<name>_placement.xml` has the `physvol`s of the sample, placed inside the World (`none_placement.xml` is
  empty). They are two files because GDML needs the volumes defined before the World and their placement
  inside it (in `geometry.gdml`).

The constants of the GDML (e.g. `sample_thickness`) can also be changed with `--set`, but only after adding
a parameter of the same name to `Simulation.yaml`, whose value replaces the one of the GDML:

```yaml
parameters:
  isotope: "Po210"
  source: "sample"
  sample_thickness: 5   # mm, constant of samples/viton.xml
```

```bash
restG4 Simulation.yaml --set sample_thickness=3
```

Such a parameter only works with `source=sample`: the geometry without sample has no `sample_thickness`, and
a parameter used nowhere is an error.

## Legacy

| Legacy | Here |
|---|---|
| alphacamm-geometry | `geometry/` (the sample in `geometry/samples/`) |
| alphacamm-simulations/*.rml | `simulations/Simulation.yaml` (`isotope`, `source`) |
| alphacamm-readouts/microbulkReadout.rml, .dec | `readouts/` (`AlphaCAMM.root`) |
| alphacamm-analysis/g4ToSignal.rml, g4Ana.rml | `simulations/Geant4ToRaw.yaml` |
| alphacamm-analysis/alphaAna.rml | `analysis/Analysis.yaml` |
| alphacamm-analysis/plots/summary.rml | `analysis/plots/Plots.yaml` |
| alphacamm-analysis/plots/trackVis.rml | the event viewers of rest-framework |
| alphacamm-analysis/macros/CompareSim.C | `analysis/plots/CompareSim.yaml` |
| alphacamm-analysis/rawToSignal.rml | `analysis/Analysis.yaml` (`input=femdaq`: the FEMDAQ files read directly) |
| Gas from the gas server (`TRestDetectorGas`) | `ArIso.root` of rest-common-transport (restGarfield), medium `Ar99_iC4H10_1` |
