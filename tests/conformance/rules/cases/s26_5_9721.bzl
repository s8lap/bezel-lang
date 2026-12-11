//! case: s26_5_9721
//! doc: spec
//! section: 26.5
//! title: an unknown method on a Mutex is a compile error at the name
//! rule: the access names no member and is a compile error at the name, the diagnostic naming the
//!   receiver's static type
//! cites: 26.5
//! expect: reject
//! diagnostic: Zed
//! notes: Harvested from rev-m86-ff1 (rf02_call_layer_diag_stands_alone_reject; #10530, fixed on r30-c1 by
//!   a091273df and d8973dfea). The source also asserted that exactly one diagnostic is issued; the
//!   corpus runner matches a diagnostic's text only, so that half is not carried.
module Conf;
import System.Threading;
// trace: Mutex (stdlib 6.2) declares Acquire, TryAcquire, AcquireAsync, TryAcquireAsync and Dispose and no `Zed`; no extension supplies it: the access names no member and is a compile error at `Zed`.
public class Program
  public static method Main()
    using var m := new Mutex();
    m.Zed();
  end Main;
end Program;
