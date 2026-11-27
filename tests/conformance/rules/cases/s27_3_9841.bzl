//! case: s27_3_9841
//! doc: spec
//! section: 27.3
//! title: a lambda returned from a conditional converts its body to the nullable return slot
//! rule: the body is typed, and its inferred return type must equal the target's return slot or
//!   implicitly convert to it
//! cites: 27.3, 7.2
//! expect: run
//! output: 5
//!   True
//! notes: Harvested from the #9622 review (r43-rev-c134-9622, m6_cond_return). With b true the lambda
//!   returns the N wrapped as N?, Age 5; with b false the lambda body `null` converts to N?, so r2 =
//!   null prints True (stdlib 9.4: bool renders True or False).
module Conf;

public record N(Age: int) end N;

public class Program
  static method Mk(n: N, b: bool): () -> N?
    if b then return lambda() => n; end;
    return lambda() => null;
  end Mk;

  public static method Main()
    var r := Mk(new N(5), true)();
    if r <> null then Console.WriteLine(r!.Age); end;
    var r2 := Mk(new N(5), false)();
    Console.WriteLine(r2 = null);
  end Main;
end Program;
