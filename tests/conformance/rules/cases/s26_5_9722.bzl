//! case: s26_5_9722
//! doc: spec
//! section: 26.5
//! title: an unknown method through a null-conditional receiver is a compile error at the name
//! rule: the access names no member and is a compile error at the name, the diagnostic naming the
//!   receiver's static type
//! cites: 26.5, 7.5
//! expect: reject
//! diagnostic: Xyz
//! notes: Harvested from rev-m86-ff1 (rf03_stopwatch_nullcond_call_reject; #10530, fixed on r30-c1 by
//!   a091273df and d8973dfea). 
module Conf;
// trace: A `?.` receiver is read at its underlying non-nullable type (§7.5), here Stopwatch, which declares no instance member `Xyz` and has no extension supplying it: the access names no member and is a compile error at `Xyz`.
import System.Diagnostics;
public class Program
  public static method Main()
    var d: Stopwatch? := new Stopwatch();
    d?.Xyz();
  end Main;
end Program;
