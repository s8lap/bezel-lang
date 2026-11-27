//! case: s27_3_9840
//! doc: spec
//! section: 27.3
//! title: a nested lambda returned at a nullable inner function slot wraps the captured value
//! rule: the body is typed, and its inferred return type must equal the target's return slot or
//!   implicitly convert to it
//! cites: 27.3, 7.2, 27.1
//! expect: run
//! stdout: 8
//! notes: Harvested from the #9622 review (r43-rev-c134-9622, g2_nested_lambda_return). The inner
//!   lambda is at the target `() -> N?`, and its body `n` has type N, which converts implicitly to N?
//!   (7.2), so the call chain yields the record with Age 8.
module Conf;

public record N(Age: int) end N;

public class Program
  static method Mk(n: N): () -> () -> N?
    return lambda() => lambda() => n;
  end Mk;

  public static method Main()
    var r := Mk(new N(8))()();
    if r <> null then Console.WriteLine(r!.Age); end;
  end Main;
end Program;
