//! case: s5_1_9960
//! doc: spec
//! section: 5.1
//! title: a nested lambda body whose record does not implement the inner interface is rejected
//! rule: a type to an interface it implements or conforms to
//! cites: 5.1, 27.3
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 10129
//! notes: Harvested from the #10129 review (rev-m77). The must-reject twin: the fix must box only a record that implements the interface.
module Conf;
// trace: Tri declares no IShape conformance, so a Tri does not convert to IShape (5.1's row needs an implemented interface); the inner body does not match the inner slot, so the nested lambda is rejected.

public interface IShape
  method Area(): int;
end IShape;

public record Sq(S: int): IShape
  public method Area(): int => S * S;
end Sq;

public record Tri(S: int)
  public method Area(): int => S;
end Tri;

public class Program
  public static method Main()
    var t := new Tri(2);
    var i: () -> () -> IShape := lambda() => lambda() => t;
    Console.WriteLine(i()().Area());
  end Main;
end Program;
