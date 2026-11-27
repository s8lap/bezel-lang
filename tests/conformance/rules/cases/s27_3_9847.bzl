//! case: s27_3_9847
//! doc: spec
//! section: 27.3
//! title: generic function slots whose return type is the type parameter admit a record lambda
//! rule: the body is typed, and its inferred return type must equal the target's return slot or
//!   implicitly convert to it
//! cites: 27.3, 14.5
//! expect: run
//! output: 8
//!   8
//! notes: Harvested from the #9622 review (r43-rev-c134-9622, n2_generic_t_return). Admitting twin
//!   (green on the base too). Run's T is N (or N?) and Wrap's T is N; the record's Age 8 is printed
//!   through both.
module Conf;

public record N(Age: int) end N;

public class Program
  static method Run<T>(f: () -> T): T => f();
  static method Wrap<T>(x: T): () -> T
    return lambda() => x;
  end Wrap;

  public static method Main()
    var n := new N(8);
    var a: N? := Run(lambda() => n);
    if a <> null then Console.WriteLine(a!.Age); end;
    var w := Wrap(n);
    Console.WriteLine(w().Age);
  end Main;
end Program;
