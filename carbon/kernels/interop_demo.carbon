// Google Carbon Language: Bidirectional C++ Interoperability Showcase
// File: interop_demo.carbon
package Polyglot.Interop api;

import Cpp library "polyglot_bridge.h";

// Carbon function directly invoking C++ standard library functions
fn BenchmarkCppBridge(cycles: i32) -> f64 {
  var start_ns: u64 = Cpp.Cpp_GetNanoseconds();

  var accumulator: f64 = 0.0;
  var i: i32 = 0;
  while (i < cycles) {
    var v: f64 = (i as f64) * 0.1;
    accumulator += Cpp.Cpp_VectorNorm4D(v, v * 0.5, 1.0, 2.0);
    i += 1;
  }

  var end_ns: u64 = Cpp.Cpp_GetNanoseconds();
  var elapsed_ns: f64 = (end_ns - start_ns) as f64;

  return elapsed_ns;
}
