//! case: s27_3_9846
//! doc: spec
//! section: 27.3
//! title: a generic call's lambda argument returned at a nullable slot
//! rule: the body is typed, and its inferred return type must equal the target's return slot or
//!   implicitly convert to it
//! cites: 27.3, 14.5
//! expect: run
//! stdout: 8
//! notes: Harvested from the #9622 review (r43-rev-c134-9622, h2_generic_ret_nullable). Whether T is
//!   inferred as N or as N?, the record (Age 8) is the value the lambda returns after conversion to the
//!   `N?` slot, so the program prints 8 and not null.
module Conf;

public record N(Age: int) end N;

public class Program
  static method Id<T>(f: () -> T): T => f();
  static method Mk(n: N): () -> N?
    return lambda() => Id(lambda() => n);
  end Mk;

  public static method Main()
    var r := Mk(new N(8))();
    if r <> null then Console.WriteLine(r!.Age); else Console.WriteLine("null"); end;
  end Main;
end Program;
