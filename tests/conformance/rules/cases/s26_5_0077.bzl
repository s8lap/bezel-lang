//! case: s26_5_0077
//! doc: spec
//! section: 26.5
//! title: an instance field read through the type name inside a lambda body is rejected
//! rule: the chain resolves against the type's nested types, enum constants and static members, declared or inherited
//! cites: 26.5, 2.7, 22.12
//! expect: reject
//! diagnostic: type name
//! notes: Harvested from the #9915 review (rev-m05m08, probe r09_in_lambda_capture_expr). The same read as
//!   s26_5_0075 in a lambda body, which the pre-fix compiler accepted with no diagnostic at all. The
//!   lambda captures nothing and returns int, so the type-name read is the only error ground.
module Conf;

public class Box
  public field: int;
end Box;

public class Program
  public static method Main()
    var f := lambda() => Box.field;
    Console.WriteLine(f());
  end Main;
end Program;
