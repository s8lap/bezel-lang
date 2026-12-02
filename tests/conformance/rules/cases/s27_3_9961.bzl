//! case: s27_3_9961
//! doc: spec
//! section: 27.3
//! title: a nested lambda that captures at both levels converts to the inner interface return slot
//! rule: its inferred return type must equal the target's return slot or implicitly convert to it
//! cites: 27.3, 5.1, 8.6
//! expect: run
//! stdout: 36
//! issue: 10129
//! notes: Harvested from the #10129 review (rev-m77). The nested literal's body is a constructor call over the outer and inner parameters and a captured local.
module Conf;
// trace: i(1)(2) builds Sq(1 + 2 + 3) = Sq(6) boxed at the IShape slot; Area is 6 * 6 = 36.

public interface IShape
  method Area(): int;
end IShape;

public record Sq(S: int): IShape
  public method Area(): int => S * S;
end Sq;

public class Program
  public static method Main()
    var a := new Sq(3);
    var i: (int) -> (int) -> IShape := lambda(x: int) => lambda(y: int) => new Sq(x + y + a.S);
    Console.WriteLine(i(1)(2).Area());
  end Main;
end Program;
