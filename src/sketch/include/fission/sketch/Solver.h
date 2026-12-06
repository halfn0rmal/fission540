#pragma once

#include "fission/sketch/Sketch.h"

#include <vector>

namespace fission::sketch {

struct SolveOptions {
    int maxIterations = 200;
    double tolerance = 1e-9;
};

struct SolveResult {
    bool converged = false;
    double residual = 0.0; // largest absolute residual at the end
    int iterations = 0;
};

// Moves the sketch's non-external geometry until every driving constraint (plus `extra`,
// e.g. a temporary drag target) is satisfied. Steps are least-norm, so under-constrained
// geometry moves as little as possible. On failure the sketch is left where the solver
// stopped; callers that need the old state should solve a copy.
SolveResult solve(Sketch& sketch, const std::vector<Constraint>& extra = {},
                  const SolveOptions& options = {});

// Moves `point` towards `target` as far as the constraints allow (points on a circle slide
// along it, fully constrained points stay). Returns false and leaves the sketch unchanged
// if no valid configuration was found.
bool drag(Sketch& sketch, Ref point, Vec2 target);

// The same with any temporary targets (several points, a radius), e.g. to drag a line.
bool drag(Sketch& sketch, const std::vector<Constraint>& targets);

struct Analysis {
    int degreesOfFreedom = 0;
    // Per geometry: every parameter is determined by the constraints.
    std::vector<bool> fullyConstrained;
};

// Degrees of freedom left at the sketch's current (solved) state.
Analysis analyse(const Sketch& sketch);

enum class AddStatus {
    Added,
    Invalid,     // wrong kinds of geometry for this constraint
    Redundant,   // already implied by the other constraints
    Conflicting, // cannot be satisfied together with the other constraints
};

// Adds a constraint and re-solves. The sketch is unchanged unless the result is Added.
// Fills in which side of a line/circle tangency and point-to-line distance keep.
AddStatus addConstraint(Sketch& sketch, Constraint constraint);

// Whether the constraint's references are of the kinds its type needs.
bool isValid(const Sketch& sketch, const Constraint& constraint);

// Current value of a dimension (mm or radians), whether or not it is satisfied.
double measure(const Sketch& sketch, const Constraint& constraint);

// Sets each driven (reference) dimension's value to its measurement.
void updateDrivenDimensions(Sketch& sketch);

} // namespace fission::sketch
