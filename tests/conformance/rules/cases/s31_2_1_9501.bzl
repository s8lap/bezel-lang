//! case: s31_2_1_9501
//! doc: spec
//! section: 31.2.1
//! title: a binding over interface alternatives is an Exception, so it chains
//!   as a cause
//! rule: The binding therefore reads `Message`, is an argument where an
//!   `Exception` is expected, and chains as a cause
//! cites: 31.2.1, 31.4
//! expect: run
//! stdout: 100
//! notes: Harvested from the rev-m47-ff1
//!   (admit_cause_is_multi_interface_alt_binding) review (corpus-candidates).
module Conf;
// trace: RetryErr derives from Exception and lists IRetryable, so the alternative `IRetryable | IFailure`
//   takes it and binds `ex` at Exception. new Exception("w", ex) borrows the cause and copies its snapshot
//   into CauseChain (31.4: the cause plus its own, empty, chain), so CauseChain.Count = 1 per iteration; 100
//   iterations = 100.
interface IRetryable
end IRetryable;
class RetryErr(m: string): Exception(m), IRetryable
end RetryErr;
public class Program
  public static method Main(): int
    var n: int := 0;
    for var i in 0..<100 do
      try
        throw new RetryErr("r");
      catch
        var ex: IRetryable | IFailure =>
          do
            using var w := new Exception("w", ex);
            n := n + w.CauseChain.Count;
          end
      end try;
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
