//! case: s27_3_9960
//! doc: spec
//! section: 27.3
//! title: a nested lambda's body converts to the enclosing target's inner interface return slot
//! rule: its inferred return type must equal the target's return slot or implicitly convert to it
//! cites: 27.3, 5.1, 8.6
//! expect: run
//! stdout: 8
//! issue: 10129
//! notes: Harvested from the #10129 review (rev-m77). The issue's literal repro: the base arm segfaulted at the nested box, so stdout decides it.
module Conf;
// trace: Sq implements IShape, so a Sq converts to IShape at a return slot (5.1, boxed per 8.6). The nested literal is typed against the inner slot () -> IShape, so i()() is a boxed IShape over Sq(2): Area is 4. h().Area() is 4 too; the sum is 8.

public interface IShape
  method Area(): int;
end IShape;

public record Sq(S: int): IShape
  public method Area(): int => S * S;
end Sq;

public class Program
  public static method Main()
    var sq := new Sq(2);
    var h: () -> IShape := lambda() => sq;
    var i: () -> () -> IShape := lambda() => lambda() => sq;
    Console.WriteLine(h().Area() + i()().Area());
  end Main;
end Program;
