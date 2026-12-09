/*
 * OpenHydroQual - Environmental Modeling Platform
 * Copyright (C) 2025 Arash Massoudieh
 *
 * This file is part of OpenHydroQual.
 *
 * OpenHydroQual is free software: you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 *
 * If you use this file in a commercial product, you must purchase a
 * commercial license. Contact arash.massoudieh@enviroinformatics.co for details.
 */


#pragma once

#include "Block.h"
#include "Link.h"
#include "Composite.h"
#include "Object.h"
#include "Source.h"
#include "constituent.h"
#include "Vector_arma.h"
#include "Matrix_arma.h"
#include "MetaModel.h"
#include "TimeSeriesSet.h"
#include "Objective_Function_Set.h"
#include "observation.h"
#include "Parameter_Set.h"
#include "reaction.h"
#include "RxnParameter.h"
#include "solutionlogger.h"
#include "ErrorHandler.h"
#include "safevector.h"
#include <string>
#include <set>
#include <omp.h>
#define outputtimeseriesprecision double
#if Q_GUI_SUPPORT
#include <QStringList>
#include "ProgressWindow.h"
#include "QTime"
#include "logwindow.h"
#endif

 // std:: qualifiers used explicitly � no 'using namespace std' in headers

#ifdef SUPER_LU
#include "Matrix_arma_sp.h"
#endif


#ifdef DEBUG
#define CVector_arma CVector
#define CMatrix_arma CMatrix
#endif // _DEBUG

class Script;
class RestorePoint;

enum class parameter_estimation_options { none, optimize, inverse_model };

struct solversettings
{
    double C_N_weight; //Crank-Nicholson Weight
    double NRtolerance = 1e-6; //Newton Raphson Tolerance
    /// Per-block mass-balance tolerance for the Newton loop. The global test
    /// (|F|/|F_0| < NRtolerance, or |dx| < 1e-10 |X| over the whole state) is
    /// dominated by the largest blocks: a model with huge-storage blocks (e.g.
    /// fixed-head boundaries at Storage = 1e12) accepts steps that leave a
    /// small, stiff block far out of balance. When > 0, a step is accepted only
    /// once, in addition, every block i satisfies
    ///     |F_i| <= nr_block_tolerance * (Q_i + 1e-3 max_j Q_j) + 1e-12,
    /// Q_i = |storage change|/dt + |own inflow| + sum |link flows| of block i
    /// (the block's own throughput), or has stopped moving, |dx_i| <= 1e-10 |X_i|.
    /// The 1e-3 max_j Q_j floor keeps nearly dry blocks, whose own throughput
    /// vanishes, from being held to a balance that is meaningless in absolute
    /// terms.
    /// In transport the test runs per (block, constituent), with the floor
    /// taken per constituent. 0 disables the test (pre-2026-09 behaviour).
    double nr_block_tolerance = 1e-3;
    /// Relative step of the finite-difference Jacobian. Column j is formed by
    /// perturbing state X_j by -jacobian_perturbation*(|X_j| + 1) (retried with
    /// the opposite sign when the column comes back non-finite or with a zero
    /// diagonal). The "+1" makes the step absolute for states much smaller than
    /// one, so models whose storages are small in the chosen units (e.g. a
    /// dimensionless mesh with cell storages of 1e-5) need a smaller value here;
    /// otherwise the step is a large fraction of the state and the Jacobian is
    /// poor. The codegen kernels use the same value (ohq::SolverSettings).
    double jacobian_perturbation = 1e-6;
    int n_threads = 16; //Number of threads
    double NR_coeff_reduction_factor = 0.8; //The coefficient to reduce the Newton-Raphson coefficient
    /// Reassemble the Jacobian at every Newton iteration instead of reusing the
    /// one assembled at the start of the step. The default (false) is the
    /// classic chord scheme: assemble once, reuse, refresh only when the step
    /// stops improving. Reassembling costs one Jacobian per iteration but gives
    /// true Newton convergence, so far fewer iterations -- and because the
    /// iteration count drives the time-step adaptation, a larger dt as well.
    bool update_jacobian_every_iteration = false;
    /// The stored (chord) Jacobian carries 1/dt on its diagonal, so it goes
    /// stale when the applied step moves away from the dt it was assembled
    /// with -- which, with dt clamped to every time series, happens almost
    /// every step. Reassemble a state variable's Jacobian when the applied dt
    /// differs from its assembly dt by more than this factor (either way).
    /// <= 1 disables the check (refresh only every 50 steps / on failure).
    double jacobian_dt_refresh_factor = 2.0;
    /// Which time series limit the step (GetMinimumNextTimeStepSize):
    /// precipitation series only (default: fewer, larger steps, but other
    /// forcing is sampled only at the step ends), or every loaded series --
    /// gate openings, imposed heads, inflows, ET inputs and precipitation
    /// (timestep_clamp_series = "All time series"; needed where fast non-rain
    /// forcing matters, e.g. imposed gate operations). The codegen kernel reads
    /// the same setting.
    bool clamp_dt_to_all_timeseries = false;
    double NR_timestep_reduction_factor = 0.75;
    double NR_timestep_reduction_factor_fail = 0.3;
    double minimum_timestep = 1e-7;
    int NR_niteration_lower = 20;
    int NR_niteration_upper = 40;
    int NR_niteration_max = 100;
    bool makeresultsuniform = false;
    bool scalediagonal = false;
    double landtozero_factor = 0;
    bool optimize_lambda = true;
    /// Form the Newton step by factorising J and solving J*dx = F, rather than
    /// building J^-1 and multiplying. Numerically identical (max|diff| 1e-17 on
    /// the 8-column study model) and much cheaper: the linear-solve time on that
    /// model drops from 67 s to 0.16 s. Default; set jacobian_method =
    /// "Inverse Jacobian" to fall back.
    bool direct_jacobian = true;
    /// Solve J*dx = F with a sparse LU (SuperLU) instead of forming a dense
    /// inverse. Set via jacobian_method = Sparse.
    bool use_sparse_solver = false;

    /// Assemble the transport Jacobian by perturbing each state variable and
    /// re-evaluating only the residual rows that variable can affect, instead of
    /// the whole residual vector. Exact, not an approximation: the skipped rows
    /// are structurally zero, and the assembled matrix is bit-identical to the
    /// full method (verified on ASM, Wetland, Column_Study and Open_Channel).
    /// Default since it is exact and much faster for models with many blocks;
    /// set jacobian_assembly = Full to fall back.
    bool dependency_jacobian = true;
    /// Assemble both ways and report max|difference|. Diagnostic only; slow.
    bool verify_jacobian = false;
    /// Resample every time series onto a uniform grid of spacing dt0 at the
    /// start of the solve, so interpol() can index by arithmetic instead of
    /// scanning. The resampling is lossy and its cost is set by dt0, a solver
    /// setting with no other bearing on memory: a 155-day, 141-point inflow
    /// record at dt0=1e-5 d expands to 1.6e7 points and the run appears to hang
    /// before the first step. It is also one-sided -- linear interpolation
    /// across a step widens each edge, which adds volume (+4.6% at dt0=1e-2,
    /// +0.43% at 1e-3 on that record). On by default, since that is the
    /// long-standing behaviour and the fast path matters for large series; set
    /// make_timeseries_uniform = No to use the series exactly as supplied.
    bool make_timeseries_uniform = true;
    /// How recorded RATES (flows on links, sources, objective functions on them)
    /// are resampled onto the dt0 output grid at the end of a run. true
    /// ("midpoint", default since 2026-10-15): continuous rather than a staircase of
    /// solver steps, and volume-conserving since 2026-12-07 -- a monotone cubic of the
    /// exact cumulative volume at step ends, averaged over each output interval
    /// (make_uniform_midpoint; linear between step midpoints before). false ("step",
    /// the behaviour before 2026-10-15): each step's rate is held constant over
    /// the step (make_uniform_step).
    bool rate_output_midpoint = true;
    bool write_solution_details = false;
    double maximum_simulation_time = 86400; //maximum simulation time allows in seconds
    int maximum_number_of_matrix_inversions = 200000; //maximum number of matrix inversions allowed
    bool RecordAllOutputs = true; //whether the results will be all recorded on not
    double timestepminfactor = 100000; // the maximum the timestep can decrease by
    double timestepmaxfactor = 50; // the maximum the timestep can increase by

    /// Reject a converged step whose solution reverses direction.
    /// A step can satisfy the Newton tolerance and still be wrong: with a
    /// timestep coarse relative to a fast reaction the scheme oscillates, and
    /// the run completes with a plausible-looking but non-monotone solution.
    /// Off by default -- genuinely oscillatory problems exist, and only the user
    /// knows whether a reversal is physical.
    bool oscillation_control = false;
    /// Reversal size, relative to the variable's own scale, that counts as
    /// oscillation rather than round-off.
    double oscillation_tolerance = 0.01;
    /// How to respond. `true` rewinds to the last restore point, which also
    /// discards the samples already spoiled; `false` simply continues from the
    /// current state with a smaller step, which is cheaper but leaves the
    /// oscillation that has already been recorded in the output.
    bool oscillation_rewind = true;
    /// Relax the ceiling imposed by a rewind after this many consecutive clean
    /// steps, doubling it each time. Applies to every rewind, whatever caused
    /// it. The trouble is usually transient --
    /// tied to a front passing through -- so holding the step down for the
    /// remainder of a long run costs far more than the episode itself.
    /// 0 disables relaxation and the ceiling stays for good.
    int oscillation_relax_after = 40;
    /// Give up after this many rewind-and-refine attempts. Each one restarts at
    /// a fifth of the step (ResetBasedOnRestorePoint), so the budget spans a
    /// factor of 5^n; refining past that only drives the residual under the
    /// Newton floor, which stops the solve entirely.
    int oscillation_max_reductions = 4;

};

struct function_operators
{
    std::vector<std::string> funcs;
    std::vector<std::string> opts;

};

struct outputs
{
    TimeSeriesSet<outputtimeseriesprecision> AllOutputs;
    TimeSeriesSet<timeseriesprecision> ObservedOutputs;
};

struct solvertemporaryvars
{
#ifdef SUPER_LU
    std::vector<CMatrix_arma_sp> Inverse_Jacobian;
#else
    std::vector<CMatrix_arma> Inverse_Jacobian;
    /// Sparse factorisable Jacobian, used when solver setting
    /// jacobian_method = Sparse. The block-diagonal structure of a model
    /// with independent sub-systems makes this dramatically cheaper than
    /// inverting the full matrix densely.
    std::vector<arma::sp_mat> Sparse_Jacobian;
#endif
    std::vector<double> NR_coefficient;
    std::vector<bool> updatejacobian;
    /// dt each state variable's stored Jacobian was assembled with (0 = none
    /// yet); see solversettings::jacobian_dt_refresh_factor.
    std::vector<double> jacobian_dt;
    /// Per-entry throughput scale Q_i filled by GetResiduals / GetResiduals_TR;
    /// see solversettings::nr_block_tolerance.
    std::vector<double> block_flux_scale;
    int MaxNumberOfIterations()
    {
        return aquiutils::Max(numiterations);
    }

    void SetUpdateJacobian(bool x)
    {
        for (unsigned int i = 0; i < updatejacobian.size(); i++)
            updatejacobian[i] = x;
    }
    std::vector<int> numiterations;
    int numiteration_tr;
    int epoch_count = 0;
    std::vector<std::string> fail_reason;
    int osc_reductions = 0;      ///< budget counter: refunded when the ceiling relaxes
    int osc_events = 0;          ///< total interventions, never refunded (reporting)
    int osc_relaxations = 0;     ///< times the ceiling was eased back
    bool osc_gave_up = false;    ///< reported that reduction is not helping
    /// Ceiling imposed whenever the solver rewinds to a restore point, for any
    /// reason -- oscillation or repeated Newton failure. Without it dt_base
    /// grows back to dt0*timestepmaxfactor within a few successful steps and
    /// whatever forced the rewind simply recurs, so the rewind buys nothing.
    double dt_ceiling = 0;       ///< 0 = none imposed
    int clean_steps = 0;         ///< consecutive good steps since the last rewind
    int osc_last_counter = -1;   ///< step index of the last cut, for cooldown
    /// Times Newton exited before iterating because the initial residual was
    /// under the hard-coded absolute floor -- the mechanism that produces a
    /// silently unchanging solution.
    long nr_below_absolute_floor = 0;
    long nr_floor_seen_at = 0;
    int null_solution_steps = 0; ///< consecutive such steps while mass is entering
    /// Last three accepted state vectors, oldest first; the oscillation test
    /// needs three increments and therefore four levels including the current.
    std::vector<std::vector<double>> osc_history;
    double t;
    double dt;
    double dt_base;
    bool SolutionFailed = false;
    /// Name of the block (or block:constituent) that most recently forced a
    /// solver failure; reported by the solution logger's summary.
    std::string last_failed_location;

    // ---- profiling counters (Stage 0) -------------------------------------
    // Always collected; cost is a few integer increments and clock reads per
    // Jacobian. Reported by the solution logger's summary so the expensive part
    // of a slow run can be identified without guessing.
    long   residual_evaluations   = 0;   ///< calls to GetResiduals()
    long   jacobian_assemblies    = 0;   ///< calls to Jacobian()/JacobianDirect()
    long   linear_solves          = 0;   ///< dense inversions or sparse solves
    double seconds_in_assembly    = 0.0;
    double seconds_in_linearsolve = 0.0;
    double seconds_in_residuals   = 0.0;
    CVector_arma Jacobia_Diagonal;
    time_t time_start; //simulation start time
    time_t simulation_duration = 0; //simulation duration
    bool first_write = true; //Has the results been written or not

};

struct simulationparameters
{
    double tstart = 0; //start time of simulation
    double tend = 1; //end time of simulation
    double dt0 = 0.01; // initial time-step size
    double write_interval = 1000; // the interval at which the outputs are written
    bool write_outputs_intermittently = false; //whether to write the outputs intermittently or not
};

struct _directories
{
    std::string inputpath;
    std::string outputpath;
    std::string default_template_path;
    std::string outputfilename = "output.txt";
    std::string observedoutputfilename = "observedoutput.txt";
};

class System : public Object
{
public:

    // =====================================================================
    // Construction, destruction, and assignment
    // =====================================================================
    System();
    virtual ~System();
    void CopyFrom(const System& other);
    System(const System& other);
    System(Script& scr);
    System& operator=(const System& other);
    bool CreateFromScript(Script& scr, const std::string& settingsfilename = "");
    void Clear();
    void clear();

    // =====================================================================
    // Entity addition
    // =====================================================================
    bool AddBlock(Block& blk, bool SetQuantities = true);
    bool AddSource(Source& src, bool SetQuantities = true);
    bool AddLink(Link& lnk, const std::string& source, const std::string& destination, bool SetQuantities = true);
    bool AddConstituent(Constituent& cnst, bool SetQuantities = true);
    bool AddReaction(Reaction& rxn, bool SetQuantities = true);
    bool AddObservation(Observation& obs, bool SetQuantities = true);
    bool AddReactionParameter(RxnParameter& rxn, bool SetQuantities = true);

    /**
     * @brief Adds a composite and creates its member blocks and internal links
     * @param cmp The composite to add; must already have its name and type set
     * @param SetQuantities Whether to populate its quantities from the metamodel
     * @return true if the composite and all of its members were created
     */
    bool AddComposite(Composite& cmp, bool SetQuantities = true);

    /**
     * @brief Exposes constituent- and reaction-derived member quantities on their composites
     * @return true on completion
     *
     * Quantities copied onto blocks when a constituent, reaction or reaction
     * parameter is added cannot be declared by a composite type, because their
     * names are only known at run time. For each such quantity found on a
     * member, a group-level property of the same name is created that fans out
     * to every member carrying it, so all members share one value. A quantity
     * the composite type declares explicitly is left alone - the author's own
     * mapping wins.
     */
    bool AddCompositeConstituentRelatedProperties();

    /**
     * @brief Dissolves a composite, leaving its members as ordinary blocks and links
     * @param compositename The composite to ungroup
     * @return true if the composite existed and was dissolved
     *
     * Members and internal links are kept exactly as they are and become
     * independent objects; the composite's own group-level property values are
     * discarded. External links are untouched - they already reference member
     * blocks. One-way: there is no regroup.
     */
    bool UngroupComposite(const std::string& compositename);

    /**
     * @brief The composite owning the named block or link, or nullptr
     */
    Composite* OwnerComposite(const std::string& objectname);
    const Composite* OwnerComposite(const std::string& objectname) const;

    /**
     * @brief Rebuilds the link/block cross-references from the stored indices
     *
     * Each block caches the indices of the links attached to it, and each link
     * caches Block* pointers to its endpoints. Both are derived from
     * s_Block_No/e_Block_No and are invalidated whenever the block or link
     * vector is erased from. Call this after any such mutation.
     */
    void RebuildLinkConnectivity();

    bool Delete(const std::string& objectname);

    // =====================================================================
    // Entity access by name
    // =====================================================================
    Block* block(const std::string& s);
    const Block* block(const string& s) const;
    Link* link(const std::string& s);
    bool IsRateLocation(const string& name);          ///< link or source: its outputs are rates
    std::set<std::string> RateOutputNames();          ///< output series holding a value over each step
    void UniformizeOutputs();                         ///< resample outputs: rates step-averaged, states linear
    const Link* link(const string& s) const;

    /**
     * @brief Turn a proposed link name into one no existing link is using
     * @param basename The name the caller wants
     * @return basename if it is free, otherwise "basename (2)", "basename (3)", ...
     *
     * Link names key deletion, output columns and every by-name lookup, so they
     * have to be unique. This matters most for two links joining the same pair
     * of blocks, which is a valid configuration but whose endpoints suggest the
     * same name for both.
     */
    std::string UniqueLinkName(const std::string& basename) const;
    Source* source(const std::string& s);
    const Source* source(const string& s) const;
    Constituent* constituent(const std::string& s);
    const Constituent* constituent(const string& s) const;
    Reaction* reaction(const std::string& s);
    const Reaction* reaction(const string& s) const;
    RxnParameter* reactionparameter(const std::string& s);
    const RxnParameter* reactionparameter(const string& s) const;
    Observation* observation(const std::string& s);
    const Observation* observation(const string& s) const;
    Parameter* parameter(const std::string& s);
    const Parameter* parameter(const string& s) const;
    Objective_Function* objectivefunction(const std::string& s);
    const Objective_Function* objectivefunction(const string& s) const;
    Composite* composite(const std::string& s);
    const Composite* composite(const string& s) const;
    Object* object(const std::string& s);
    const Object* object(const string& s) const;
    Object* settings(const std::string& s);
    const Object* settings(const string& s) const;
    int blockid(const std::string& s);
    int linkid(const std::string& s);
    int blockid(const string& s) const;
    int linkid(const string& s) const;

    // =====================================================================
    // Entity access by index
    // =====================================================================
    Block* block(unsigned int i)
    {
        if (i < blocks.size()) return &blocks[i];
        return nullptr;
    }

    const Block* block(unsigned int i) const
    {
        if (i < blocks.size()) return &blocks[i];
        return nullptr;
    }

    Link* link(unsigned int i)
    {
        if (i < links.size()) return &links[i];
        return nullptr;
    }

    Composite* composite(unsigned int i)
    {
        if (i < composites.size()) return &composites[i];
        return nullptr;
    }

    const Composite* composite(unsigned int i) const
    {
        if (i < composites.size()) return &composites[i];
        return nullptr;
    }

    const Link* link(unsigned int i) const
    {
        if (i < links.size()) return &links[i];
        return nullptr;
    }

    Source* source(unsigned int i)
    {
        if (i < sources.size()) return &sources[i];
        return nullptr;
    }

    const Source* source(unsigned int i) const
    {
        if (i < sources.size()) return &sources[i];
        return nullptr;
    }


    Constituent* constituent(unsigned int i)
    {
        if (i < constituents.size()) return &constituents[i];
        return nullptr;
    }

    const Constituent* constituent(unsigned int i) const
    {
        if (i < constituents.size()) return &constituents[i];
        return nullptr;
    }

    Reaction* reaction(unsigned int i)
    {
        if (i < reactions.size()) return &reactions[i];
        return nullptr;
    }

    const Reaction* reaction(unsigned int i) const
    {
        if (i < reactions.size()) return &reactions[i];
        return nullptr;
    }

    RxnParameter* reactionparameter(unsigned int i)
    {
        if (i < reaction_parameters.size()) return &reaction_parameters[i];
        return nullptr;
    }

    const RxnParameter* reactionparameter(unsigned int i) const
    {
        if (i < reaction_parameters.size()) return &reaction_parameters[i];
        return nullptr;
    }

    Observation* observation(unsigned int i)
    {
        if (i < observations.size()) return &observations[i];
        return nullptr;
    }

    const Observation* observation(unsigned int i) const
    {
        if (i < observations.size()) return &observations[i];
        return nullptr;
    }

    Objective_Function* objectivefunction(unsigned int i)
    {
        if (i < objective_function_set.size()) return objective_function_set[i];
        return nullptr;
    }

    const Objective_Function* objectivefunction(unsigned int i) const
    {
        if (i < objective_function_set.size()) return objective_function_set[i];
        return nullptr;
    }

    Object* Setting(unsigned int i)
    {
        if (i < Settings.size()) return &Settings[i];
        return nullptr;
    }

    // =====================================================================
    // Entity counts
    //   [CHANGE] Add const to all count methods
    // =====================================================================
    unsigned int BlockCount() const { return blocks.size(); }
    unsigned int LinksCount() const { return links.size(); }
    unsigned int CompositesCount() const { return composites.size(); }
    unsigned int SourcesCount() const { return sources.size(); }
    unsigned int ConstituentsCount() const { return constituents.size(); }
    unsigned int ReactionsCount() const { return reactions.size(); }
    unsigned int ReactionParametersCount() const { return reaction_parameters.size(); }
    unsigned int ObservationsCount() const { return observations.size(); }
    unsigned int SettingsCount() const { return Settings.size(); }
    unsigned int ParametersCount() const { return Parameters().size(); }
    unsigned int ObjectiveFunctionsCount() { return ObjectiveFunctions().size(); }
    unsigned int ObjectiveFunctionsCount() const { return objective_function_set.size(); }

    // =====================================================================
    // Entity name listing
    //   [CHANGE] Add const � these only iterate and collect names
    // =====================================================================
    std::vector<std::string> GetAllBlockNames() const;
    std::vector<std::string> GetAllLinkNames() const;
    std::vector<std::string> GetAllSourceNames() const;
    std::vector<std::string> GetAllReactionNames() const;
    std::vector<std::string> GetAllObservationNames() const;

    // =====================================================================
    // Entity type listing
    //   [CHANGE] Add const � these only iterate and collect types
    // =====================================================================
    std::vector<std::string> GetAllBlockTypes() const;
    std::vector<std::string> GetAllLinkTypes() const;
    std::vector<std::string> GetAllCompositeTypes() const;
    std::vector<std::string> GetAllSourceTypes() const;
    std::vector<std::string> GetAllTypesOf(const std::string& type) const;

    // =====================================================================
    // Graph topology
    // =====================================================================
    SafeVector<int> ConnectedBlocksTo(int blockid);
    SafeVector<int> ConnectedBlocksFrom(int blockid);
    SafeVector<int> SetLimitedOutFlow(int blockid, const std::string& variable, bool outflowlimited);

    /**
     * @brief Recursive worker for SetLimitedOutFlow
     * @param visited Blocks already flagged in this propagation; prevents the
     *        walk from revisiting a block reached through a cycle or through
     *        two links that share the same pair of endpoints.
     */
    SafeVector<int> SetLimitedOutFlow(int blockid, const std::string& variable, bool outflowlimited,
                                      SafeVector<int>& visited);
    void DisconnectLink(const std::string linkname);

    // =====================================================================
    // Solver
    // =====================================================================
    /// Virtual so an alternative forward model (KernelSystem, which evaluates a
    /// codegen-generated library) is reached even through a System& . It was
    /// non-virtual and merely shadowed, so a GA templated on the concrete type
    /// optimised with the kernel while any helper taking System& -- notably
    /// WriteForwardRunOutputs -- silently re-ran the interpreter and reported
    /// ITS objective. The two disagree wherever the control law switches often,
    /// so the value written to objective_function_values.txt did not belong to
    /// the model that had just been optimised.
    virtual bool Solve(bool ApplyParams = false, bool uniformize_outputs = true);
    // Interval-by-interval simulation (closed-loop control, e.g. from Python):
    // BeginStepping() initializes exactly as Solve() does; AdvanceTo(t) continues
    // the run to t (clamped to tend) without re-initializing, so states, edits to
    // forcing time series and objective-function series carry over between
    // calls; EndStepping() finalizes the outputs. Solve() is equivalent to
    // BeginStepping + AdvanceTo(tend) + EndStepping.
    bool BeginStepping(bool applyparameters = false);
    bool AdvanceTo(double t);
    void EndStepping(bool uniformize_outputs = true);
    bool IsStepping() const { return stepping_restorepoint != nullptr; }
    bool Update(const std::string& variable = "");
    bool Renew(const std::string& variable);
    bool OneStepSolve(unsigned int i, bool transport = false);
    double& GetTime() { return SolverTempVars.t; }
    double& dt() { return SolverTempVars.dt; }
    double& tend() { return SimulationParameters.tend; }
    double& tstart() { return SimulationParameters.tstart; }
    //   [CHANGE] Add const
    double dt0() const { return SimulationParameters.dt0; }
    int EpochCount() const { return SolverTempVars.epoch_count; }
    bool GetSolutionFailed() const { return SolverTempVars.SolutionFailed; }
    // Lets an alternative forward-model back end (the codegen kernel used by
    // OHQ-GA/OHQ-MCMC --kernel) report a failed solve; SolverTempVars is private.
    void SetSolutionFailed(bool f) { SolverTempVars.SolutionFailed = f; }
    const solversettings& GetSolverSettings() const { return SolverSettings; }
    // Resamples a recorded RATE series onto the dt0 grid as the
    // rate_output_interpolation setting says (step or midpoint).
    template<class TS> TS UniformRate(const TS& ts) const
    {   return SolverSettings.rate_output_midpoint
            ? ts.make_uniform_midpoint(SimulationParameters.dt0, SimulationParameters.tstart)
            : ts.make_uniform_step(SimulationParameters.dt0, SimulationParameters.tstart); }
    //   [CHANGE] Add const
    time_t GetSimulationDuration() const { return SolverTempVars.simulation_duration; }
    void SetSimulationDuration(const time_t& duration) { SolverTempVars.simulation_duration = duration; }
    void SetNumThreads(unsigned int i) { SolverSettings.n_threads = i; }
    //   [CHANGE] Add const
    int NumThreads() const { return SolverSettings.n_threads; }
    double& GetSimulationTime();
    void SetRecordResults(bool recresults) { SolverSettings.RecordAllOutputs = recresults; }
    //   [CHANGE] Add const
    bool RecordResults() const { return SolverSettings.RecordAllOutputs; }
    // read-only accessors for the restore-point settings (private members), so
    // the codegen can emit them; no behaviour change.
    unsigned int RestoreInterval() const { return restore_interval; }
    unsigned int RestorePointMaxUses() const { return restore_point_max_uses; }
    void SetParameterEstimationMode(parameter_estimation_options mode = parameter_estimation_options::none);
    parameter_estimation_options GetParameterEstimationMode() const { return ParameterEstimationMode; }
    bool stop_triggered = false;

    // =====================================================================
    // Solver settings (from script/properties)
    // =====================================================================
    bool SetProp(const std::string& s, const double& val);
    bool SetProperty(const std::string& s, const std::string& val);
    bool SetSystemSettingsObjectProperties(const std::string& s, const std::string& val, bool checkcritetia = false);

    // =====================================================================
    // Solution logging
    // =====================================================================
    void SetSolutionLogger(SolutionLogger& slnlogger);
    bool SetSolutionLogger(const std::string& filename);
    SolutionLogger* GetSolutionLogger();

    // =====================================================================
    // Outputs and results
    // =====================================================================
    TimeSeriesSet<outputtimeseriesprecision>& GetOutputs() { return Outputs.AllOutputs; }
    TimeSeriesSet<timeseriesprecision>& GetObservedOutputs() { return Outputs.ObservedOutputs; }
    bool TransferResultsFrom(System* other);
    bool WriteOutPuts();
    //   [CHANGE] Add const
    bool WriteIntermittently() const { return SimulationParameters.write_outputs_intermittently; }
    void SetOutputItems();
    bool SetLoadedOutputItems();

    // =====================================================================
    // Parameters
    // =====================================================================
    Parameter* GetParameter(const std::string& name) { return parameter_set[name]; }
    Parameter* GetParameter(int i) { return parameter_set[i]; }
    Parameter_Set& Parameters() { return parameter_set; }
    Parameter_Set Parameters() const { return parameter_set; }
    bool AppendParameter(const std::string& paramname, const double& lower_limit, const double& upper_limit, const std::string& prior_distribution = "normal");
    bool AppendParameter(const std::string& paramname, const Parameter& param);
    bool SetAsParameter(const std::string& location, const std::string& quantity, const std::string& parametername);
    bool SetAsParameter(const std::string& location, const std::string& quantity, const std::string& parametername, bool Full);
    bool RemoveAsParameter(const std::string& location, const std::string& quantity, const std::string& parametername);
    bool SetParameterValue(const std::string& paramname, const double& val);
    bool SetParameterValue(int i, const double& val);
    bool ApplyParameters();

    // =====================================================================
    // Objective functions
    // =====================================================================
    Objective_Function_Set& ObjectiveFunctions() { return objective_function_set; }
    const Objective_Function_Set& ObjectiveFunctions() const { return objective_function_set; }
    Objective_Function_Set* ObjectiveFunctionSet() { return &objective_function_set; }
    Objective_Function* ObjectiveFunction(const std::string& name);
    CVector ObjectiveFunctionValues() { return objective_function_set.Objective_Values(); }
    void AppendObjectiveFunction(const std::string& name, const Objective_Function&, double weight = 1);
    bool AppendObjectiveFunction(const std::string& name, const std::string& location, const Expression& exp, double weight = 1);
    double GetObjectiveFunctionValue();
    TimeSeries<timeseriesprecision>* GetObjectiveFunctionTimeSeries(const std::string& name) { return ObjectiveFunction(name)->GetTimeSeries(); }
    TimeSeriesSet<timeseriesprecision> GetModeledObjectiveFunctions();
    double CalcMisfit();

    // -----------------------------------------------------------------
    // Residual decomposition of CalcMisfit(), concatenated over every
    // observation, for Levenberg-Marquardt. On return:
    //
    //   0.5*||r||^2 + sum_k log_sigma_coeff_k*log(sigma_k)  ==  CalcMisfit()
    //
    // and the per-observation blocks are handed back alongside so a caller can
    // profile each sigma out analytically. Populates fit_measures exactly as
    // CalcMisfit() does.
    //
    // Returns false when some observation uses a comparison method with no
    // sum-of-squares form ("Similarity"); `residuals` is then meaningless and
    // the caller must fall back to a derivative-free method. `offender` names
    // the first such observation.
    // -----------------------------------------------------------------
    bool ResidualVector(std::vector<double> &residuals,
                        std::vector<ResidualBlock> &blocks,
                        std::string *offender = nullptr);
    std::vector<double> fit_measures;

    // =====================================================================
    // Observations
    // =====================================================================
    SafeVector<Observation>* Observations() { return &observations; }

    // =====================================================================
    // Constituent management
    //   [CHANGE] Move to private: AddConstituentRelatePropertiestoMetalModel,
    //            GetToBeCopiedQuantities (both overloads),
    //            AddAllConstituentRelateProperties (all overloads),
    //            AddConstituentRelateProperties
    //   These are internal mechanics called only during Add operations.
    //   Keep public: AllConstituents, AllReactionParameters, RenameConstituents,
    //                EraseConstituentRelatedProperties, AddPropertytoAllBlocks/Links,
    //                UpdateAddedPropertiestoAllBlockLinks
    // =====================================================================
    std::vector<std::string> AllConstituents();
    std::vector<std::string> AllReactionParameters();
    void RenameConstituents(const std::string& oldname, const std::string& newname);
    /**
     * @brief Points everything that refers to an object by name at its new name
     * @param oldname The object's name before the rename
     * @param newname The object's name after the rename
     *
     * Links hold their blocks directly and need nothing, but observations and
     * objective functions name the object they read ("object"), parameters name
     * the objects they drive, quantities name the parameter assigned to them, and
     * source quantities name their source. Call after the object itself has been
     * renamed.
     */
    void RenameObjectReferences(const std::string& oldname, const std::string& newname);
    bool EraseConstituentRelatedProperties(const std::string& constituent_name);
    void AddPropertytoAllBlocks(const std::string& name, Quan& quan);
    void AddPropertytoAllLinks(const std::string& name, Quan& quan);
    void UpdateAddedPropertiestoAllBlockLinks();

    // =====================================================================
    // MetaModel and templates
    // =====================================================================
    MetaModel* GetMetaModel() { return &metamodel; }
    QuanSet* GetModel(const std::string& type) { if (metamodel.Count(type) == 1) return metamodel[type]; else return nullptr; }
    bool GetQuanTemplate(const std::string& filename);
    bool AppendQuanTemplate(const std::string& filename);

    /**
     * @brief Locate a template file, falling back to the default template folder
     * @param filename Path or bare file name as written in a model file or a "requires" list
     * @return The path the file was found at, or "" if it was not found anywhere
     *
     * A path that exists is used as given; otherwise the file name alone is
     * looked up under DefaultTemplatePath(). This is what lets a "requires"
     * entry be a bare name such as "unsaturated_soil.json" and still resolve on
     * a machine where the templates live somewhere else.
     */
    std::string ResolveTemplatePath(const std::string& filename);

    /**
     * @brief Read the "requires" list from a template file without loading it
     * @param path Resolved path to the template file
     * @param required Receives the declared dependencies, in declaration order
     * @param error Receives a description if the file cannot be read or parsed
     * @return false if the file could not be opened, parsed, or "requires" is malformed
     */
    static bool ReadTemplateRequires(const std::string& path,
                                     std::vector<std::string>& required,
                                     std::string& error);

    /**
     * @brief Walk the "requires" graph of a template and build its load order
     * @param filename Template to resolve, as written by the caller
     * @param loadorder Receives resolved paths, dependencies before dependants
     * @param chain Files currently being resolved; used to detect cycles. Pass empty.
     * @return false on a missing file, a malformed "requires", or a circular dependency
     *
     * Nothing is loaded and no state is touched, so a failure here leaves the
     * metamodel exactly as it was. Templates already present in
     * loadedtemplates are skipped.
     */
    bool CollectTemplateDependencies(const std::string& filename,
                                     std::vector<std::string>& loadorder,
                                     std::vector<std::string>& chain);

    /**
     * @brief Parse a resolved load order into the metamodel
     * @param loadorder Paths produced by CollectTemplateDependencies
     * @return false if any file failed to parse
     */
    bool LoadTemplateFiles(const std::vector<std::string>& loadorder);

    void CopyQuansToMembers();
    bool ReadSystemSettingsTemplate(const std::string& filename);
    void SetSystemSettings();
    void SetSettingsParameter(const std::string& name, const double& value);
    void AddSolveVariableOrder(const std::string& variable) { solvevariableorder.push_back(variable); }

    // =====================================================================
    // Paths and directories
    // =====================================================================
    void SetWorkingFolder(const std::string& path) { paths.inputpath = path; }
    //   [CHANGE] Add const to all path getters
    std::string GetWorkingFolder() const { return paths.inputpath; }
    std::string InputPath() const { return paths.inputpath; }
    std::string OutputPath() const { return paths.outputpath; }
    std::string ObservedOutputFileName() const { return paths.observedoutputfilename; }
    std::string OutputFileName() const { return paths.outputfilename; }
    //   [CHANGE] DefaultTemplatePath has a side effect (cout). Remove the cout
    //   and add const, or split into getter/setter:
    std::string& DefaultTemplatePath() {
        return paths.default_template_path;
    }
    void SetDefaultTemplatePath(const std::string& path) { paths.default_template_path = path; }

    // =====================================================================
    // Expression operators and functions
    //   [CHANGE] Add const
    // =====================================================================
    std::vector<std::string> exp_functions() const { return func_operators.funcs; }
    std::vector<std::string> exp_operators() const { return func_operators.opts; }
    static const vector<string> operators;
    static const vector<string> functions;

    // =====================================================================
    // Messaging, errors, and verification
    // =====================================================================
    // Silences all console output from this System: progress messages, solver
    // failure notices and the error-handler echo. Errors are still recorded and
    // still written by errorhandler.Write(). Settable from a script with
    // `setvalue; object=system, quantity=silent, value=1`.
    void SetSilent(bool _s) { silent = _s; errorhandler.SetSilent(_s); }
    bool IsSilent() const { return silent; }
    void ShowMessage(const std::string& msg) { if (!silent) std::cout << msg << std::endl; }
    ErrorHandler errorhandler;
    ErrorHandler* GetErrorHandler() { return &errorhandler; }
    ErrorHandler VerifyAllQuantities();
    bool Echo(const std::string& object, const std::string& quantity = "", const std::string& feature = "");

    void SetAllParents();                   
    void SetVariableParents();              
    void SetQuanPointers();                 
    void UnUpdateAllVariables();
    void BindQuanGenerations();             // install generation pointers, once per solve
    bool CalcAllInitialValues();            
    bool InitiatePrecalculatedFunctions();  
    void InitOpenMP();      
    void MakeTimeSeriesUniform(const double& increment);  
    void ResetAllowLimitedFlows(bool allow);              
    bool VerifyAsSource(Block* blk, Link* lnk);           
    bool VerifyAsDestination(Block* blk, Link* lnk);      
    void WriteObjectsToLogger();            
    void WriteBlocksStates(const std::string& variable, const Expression::timing& tmg);   
    void WriteLinksStates(const std::string& variable, const Expression::timing& tmg);    
    bool CopyStateVariablesFrom(System* sys);
    /// Sum of |x| over the transport state (constituent masses), and over the
    /// inflow loadings. Used to catch a solution that is identically zero while
    /// mass is crossing the boundary.
    void TransportMassAndLoading(double& mass, double& loading);
    /// Concatenated state vector at `tmg`, in solution order (the solved
    /// variables -- Storage and the constituent masses).
    std::vector<double> GatherSolvedState(const Expression::timing& tmg);
    /// Components of the solved state whose last three increments alternate in
    /// sign by more than `tol` relative to their own magnitude. Same criterion
    /// as TimeSeries::wiggle_sl, applied to the state rather than to the
    /// recorded outputs: far fewer values to test, and independent of whether
    /// outputs are being recorded at all.
    int CountOscillatingStates(double tol);
    bool ResetBasedOnRestorePoint(RestorePoint* rp);
    SafeVector<TimeSeries<timeseriesprecision>*> GetTimeSeries(bool onlyprecip);
    double GetMinimumNextTimeStepSize();
    Object* GetObjectBasedOnPrimaryKey(const std::string& s);
    /// Templates the user or the model file asked for explicitly. This is what
    /// gets written back out as "addtemplate" lines; dependencies pulled in
    /// through a "requires" list are deliberately not listed, so a saved model
    /// keeps working if a plugin's dependencies later change.
    std::vector<std::string> addedtemplates;

    /// Lower-cased file names of every template actually parsed into the
    /// metamodel, whether requested explicitly or pulled in as a dependency.
    /// Used to load each file once regardless of how its path was spelled.
    std::vector<std::string> loadedtemplates;
    void MakeObjectiveFunctionExpressionUniform();
    void MakeObservationsExpressionUniform();
    void UpdateObjectiveFunctions(double t);
    void UpdateObservations(double t);


    // =====================================================================
   // Constituent-related properties management
   // =====================================================================
    bool AddAllConstituentRelateProperties(Block* blk = nullptr);
    bool AddAllConstituentRelateProperties(Link* lnk = nullptr);
    bool AddAllConstituentRelateProperties(Reaction* rxn = nullptr);
    bool AddAllConstituentRelateProperties(Source* src = nullptr);
    void AddConstituentRelatePropertiestoMetalModel();
    bool AddConstituentRelateProperties(Object* constituent);


    // =====================================================================
    // Serialization � Script
    // =====================================================================
    /**
     * @brief Writes the model out as a command script
     * @param filename Destination file
     * @param templatefilename Main template to emit a "loadtemplate" line for
     * @param addedtemplates Additional templates to emit "addtemplate" lines for
     * @param expand_composites Write members individually instead of as composites
     * @return true on success
     *
     * By default each composite is written as a single "create composite" line
     * and its members and internal links are omitted, since they are
     * regenerated from the template on load. External links referencing a
     * member are written against the composite instead, and re-resolved to a
     * member by link type when the file is read back.
     *
     * With expand_composites set, composites are skipped entirely and their
     * members and internal links are written as ordinary blocks and links -
     * the same output an ungrouped model produces. Use it to export a model
     * that older builds, or tools unaware of composites, can read.
     */
    bool SavetoScriptFile(const std::string& filename, const std::string& templatefilename = "", const std::vector<std::string>& addedtemplates = std::vector<std::string>(), bool expand_composites = false);

    // =====================================================================
    // Serialization � JSON (Qt-dependent)
    // =====================================================================
#if defined(QT_GUI_SUPPORT) || defined (Q_JSON_SUPPORT)
    /**
     * @brief Writes the model out as JSON
     * @param expand_composites Write members individually instead of as composites
     *
     * Mirrors SavetoScriptFile: by default composites are written as single
     * entries under "Composites" and their members and internal links are
     * omitted, with external links recorded against the composite. With
     * expand_composites set, the output contains only ordinary blocks and
     * links, exactly as it did before composites existed.
     */
    bool SavetoJson(const std::string& filename, const std::vector<std::string>& _addedtemplates, bool allvariable = false, bool calculatevalue = false, bool expand_composites = false);
    bool LoadfromJson(const QString& jsonfilename);
    bool LoadfromJson(const QJsonDocument& jsondoc);
    bool LoadfromJson(const QJsonObject& jsondoc);
    bool SaveStateVariableToJson(const std::string& variable, const std::string& filename);
    bool LoadStateVariableFromJson(const std::string& variable, const std::string& filename);
    QJsonObject toJsonObjectFull() const;
    bool SaveFullStateTo(const QString& filename) const;
#endif

    // =====================================================================
    // Qt GUI support
    // =====================================================================
#if defined(QT_GUI_SUPPORT) || defined (Q_JSON_SUPPORT)
    QStringList QGetAllCategoryTypes();
    QStringList QGetAllObjectsofTypes(QString _type);
    QStringList QGetAllObjectsofTypeCategory(QString _type);
    void Translate(double dx, double dy);

    /// Extracts all unique properties from blocks and links that have
    /// include_in_output set to true. Returns vector of (name, description) pairs.
    std::vector<std::pair<std::string, std::string>> GetOutputProperties();
#endif

#ifdef Q_GUI_SUPPORT
    ProgressWindow* RunTimewindow() { return rtw; }
    void SetProgressWindow(ProgressWindow* _rtw) { rtw = _rtw; }
    logwindow* LogWindow() { return _logWindow; }
    void SetLogWindow(logwindow* lgwnd) { _logWindow = lgwnd; }
#endif

protected:

private:

    // =====================================================================
    // Entity containers
    // =====================================================================
    SafeVector<Block> blocks;
    SafeVector<Link> links;
    SafeVector<Composite> composites;
    SafeVector<Source> sources;
    SafeVector<Constituent> constituents;
    SafeVector<Reaction> reactions;
    SafeVector<RxnParameter> reaction_parameters;
    SafeVector<Object> Settings;
    SafeVector<Observation> observations;
    std::map<std::string, Quan> addedpropertiestoallblocks;
    std::map<std::string, Quan> addedpropertiestoalllinks;

    // =====================================================================
    // Constituent management (internal)
    // =====================================================================
    std::vector<Quan> GetToBeCopiedQuantities();
    std::vector<Quan> GetToBeCopiedQuantities(Object* consttnt, const object_type& object_typ = object_type::none);
    bool AddAllConstituentRelateProperties();
    

    // =====================================================================
    // MetaModel
    // =====================================================================
    MetaModel metamodel;
    void TransferQuantitiesFromMetaModel();
    void AppendQuantitiesFromMetaModel();
    void PopulateFunctionOperators();
    function_operators func_operators;

    // =====================================================================
    // Solver internals
    // =====================================================================
    solversettings SolverSettings;
    simulationparameters SimulationParameters;
    solvertemporaryvars SolverTempVars;
    std::vector<std::string> solvevariableorder;

    std::vector<bool> OneStepSolve();
    //   [CHANGE] Add const to variable parameter where applicable
    CVector_arma GetResiduals(const std::string& variable, CVector_arma& X, bool transport = false);
    CVector_arma GetResiduals_TR(const std::string& variable, CVector_arma& X);
    CMatrix_arma Jacobian(const std::string& variable, CVector_arma& X, bool transport = false);
    /// Dependency-aware transport Jacobian (jacobian_assembly = Dependency).
    CMatrix_arma JacobianDependency(const std::string& variable, CVector_arma& X, bool transport);
    /// Residual rows for one block and its link neighbours only, patched into F.
    void GetResiduals_TR_Rows(const std::string& variable, CVector_arma& X,
                              int perturbed_index, CVector_arma& F);
    /// Blocks whose residuals can change when the given block's state changes.
    std::vector<int> AffectedBlocks(int blockno);
    CMatrix_arma JacobianDirect(const std::string& variable, CVector_arma& X, bool transport);
    CVector_arma Jacobian(const std::string& variable, CVector_arma& V, CVector_arma& F0, int i, bool transport = false);
#ifdef SUPER_LU
    CMatrix_arma_sp Jacobian_SP(const std::string& variable, CVector_arma& X, bool transport = false);
    CMatrix_arma_sp JacobianDirect_SP(const std::string& variable, CVector_arma& X, bool transport);
#endif

    // Newton-Raphson solver steps
    bool ComputeNewtonStep(const std::string& variable, CVector_arma& X, CVector_arma& X1,
        CVector_arma& dx, const CVector_arma& F,
        unsigned int statevarno, bool transport,
        const std::vector<bool>& outflowlimitstatus_old);

    enum class NRAdjustResult { ok, failed };

    NRAdjustResult AdjustNRCoefficient(CVector_arma& X, const CVector_arma& X_past,
        const CVector_arma& X1, const CVector_arma& F,
        const CVector_arma& F1,
        double err, double& err_p,
        unsigned int statevarno, bool transport,
        int ini_max_error_block,
        double& error_increase_counter,
        const std::vector<bool>& outflowlimitstatus_old);

    void InitializeOneStep(const std::string& variable, unsigned int statevarno, bool transport,
        std::vector<bool>& outflowlimitstatus_old);

    // =====================================================================
    // State variable management
    // =====================================================================
    CVector_arma CalcStateVariables(const std::string& variable, const Expression::timing& tmg = Expression::timing::past);
    CVector_arma GetStateVariables(const std::string& variable, const Expression::timing& tmg = Expression::timing::past, bool transport = false);
    CVector_arma GetStateVariables_for_direct_Jacobian(const std::string& variable, const Expression::timing& tmg, bool transport);
    void SetStateVariables(const std::string& variable, CVector_arma& X, const Expression::timing& tmg = Expression::timing::present, bool transport = false);
    void SetStateVariables_for_direct_Jacobian(const std::string& variable, CVector_arma& X, const Expression::timing& tmg, bool transport);
    void SetStateVariables_TR(const std::string& variable, CVector_arma& X, const Expression::timing& tmg = Expression::timing::present);
    void SetNumberOfStateVariables(unsigned int n)
    {
        SolverTempVars.fail_reason.resize(n);
        SolverTempVars.Inverse_Jacobian.resize(n);
        SolverTempVars.Sparse_Jacobian.resize(n);
        SolverTempVars.NR_coefficient.resize(n);
        SolverTempVars.numiterations.resize(n);
        SolverTempVars.updatejacobian.resize(n);
        SolverTempVars.jacobian_dt.assign(n, 0.0);
    }
    
    std::pair<int, int> GetBlockConstituentValue(unsigned int i) const;
    std::string GetBlockConstituentSring(unsigned int i) const;
    std::string GetBlockConstituent(unsigned int i) const;

    // =====================================================================
    // Flow calculations
    // =====================================================================
    bool CalculateFlows(const std::string& var, const Expression::timing& tmg = Expression::timing::present);
    double Gradient(Object* obj, Object* wrt, const std::string& dependent_var, const std::string& independent_var);
    CVector_arma Gradient(Object* obj, const std::string& independent_var);
    void CorrectStoragesBasedonFluxes(const std::string& variable);
    void CalculateAllExpressions(Expression::timing tmg = Expression::timing::present);
    void CalcAllExpressions(const Expression::timing& tmg, bool force_all = true, bool dolinks = true);

    // =====================================================================
    // Outflow limiting
    // =====================================================================
    std::vector<bool> GetOutflowLimitedVector();
    std::vector<double> GetOutflowLimitFactorVector(const Expression::timing& tmg);
    void SetOutflowLimitedVector(const std::vector<bool>& x);
    CVector GetBlocksOutflowFactors(const Expression::timing& tmg);
    CVector GetLinkssOutflowFactors(const Expression::timing& tmg);
    bool OutFlowCanOccur(int blockno, const std::string& variable);

    // =====================================================================
    // Output management
    // =====================================================================
    outputs Outputs;
    void InitiateOutputs();
    void PopulateOutputs(bool links = true);
    void PopulateOutputs(bool links, double t_stamp);

    // =====================================================================
    // Solver logging
    // =====================================================================
    SolutionLogger* solutionlogger = nullptr;
    void LogJacobianFailure(const CMatrix_arma& J, bool transport);
    void LogErrorIncrease(double err_p, double err, bool transport, int ini_max_error_block);
    void LogIterationLimitExceeded(const CVector_arma& F, const CVector_arma& X, const CMatrix_arma& InvJ,
        double err, double err_ini, double X_norm, bool transport,
        unsigned int statevarno, int ini_max_error_block);
    void LogErrorKeptIncreasing(const CVector_arma& F, bool transport, unsigned int statevarno);// In System.h private section:
    void InitializeSolver(bool applyparameters);
    bool AdvanceSolver(double t_stop, RestorePoint& restorepoint, int& counter,
                       int& fail_counter, double& progress, double& progress_p);
    RestorePoint* stepping_restorepoint = nullptr;   // owned; set while stepping
    int stepping_counter = 0;
    int stepping_fail_counter = 0;
    double stepping_progress = 0;
    double stepping_progress_p = 0;
    void FinalizeOutputs(bool uniformizeoutput);
    void HandleSolveFailure(int& fail_counter, RestorePoint& restorepoint);
    void HandleSolveSuccess(int& counter, int& fail_counter, RestorePoint& restorepoint,
        double progress, double progress_p);
    bool CheckTerminationConditions();
    void LogMessage(const string& msg, bool isWarning = false);
    void LogDetails(const string& msg);

    // =====================================================================
    // Other private state
    // =====================================================================
    Objective_Function_Set objective_function_set;
    Parameter_Set parameter_set;
    parameter_estimation_options ParameterEstimationMode = parameter_estimation_options::none;
    bool silent = false;   // was uninitialised: a fresh System had an indeterminate verbosity
    _directories paths;
    std::vector<TimeSeries<timeseriesprecision>*> alltimeseries;
    /// How many times a single restore point may be reused before the solver
    /// refuses to rewind to it again. Guards against rewinding forever to a
    /// state the solver cannot get past; raise it together with a shorter
    /// restore_interval to let oscillation control work harder.
    unsigned int restore_point_max_uses = 2;
    /// Steps between restore points. A rewind returns to the last one, so this
    /// sets how much work an oscillation rewind discards (up to this many
    /// steps) and how often the state is copied. Smaller = cheaper, better
    /// targeted rewinds, at the cost of more frequent copying.
    unsigned int restore_interval = 200;

#ifndef NO_OPENMP
    omp_lock_t lock;
#endif
#ifdef Q_GUI_SUPPORT
    ProgressWindow* rtw = nullptr;
    logwindow* _logWindow = nullptr;
#endif


};
