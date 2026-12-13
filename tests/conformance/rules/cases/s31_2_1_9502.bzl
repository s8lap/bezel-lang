//! case: s31_2_1_9502
//! doc: spec
//! section: 31.2.1
//! title: a catch binding over an interface arm is an Exception argument for
//!   a cause
//! rule: a binding arm over an interface binds `name` at `Exception`
//! cites: 31.2.1, 31.4
//! expect: run
//! stdout: 200
//! notes: Harvested from the r45-m47-ff1
//!   (admit_cause_is_interface_catch_arm_binding) review (corpus-candidates).
module Conf;
import System.Threading;
// trace: TimeoutException is declared `TimeoutException: Exception, IFailure` (stdlib TimeoutException), so
//   the arm `var f: IFailure` takes it and binds f at Exception; new Exception("w", f) chains it as a cause
//   (31.2.1): CauseChain.Count = 1 per iteration, 200 iterations = 200.
class C
  public static method Main(): int
    var n: int := 0;
    for var i in 0..<200 do
      try
        throw new TimeoutException("t");
      catch
        var f: IFailure =>
          do
            using var w := new Exception("w", f);
            n := n + w.CauseChain.Count;
          end
      end try;
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end C;
