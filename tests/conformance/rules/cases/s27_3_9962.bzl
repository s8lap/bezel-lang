//! case: s27_3_9962
//! doc: spec
//! section: 27.3
//! title: a nested lambda's block body that returns a value converts to the inner interface return slot
//! rule: its inferred return type must equal the target's return slot or implicitly convert to it
//! cites: 27.3, 5.1, 8.6
//! expect: run
//! stdout: 9
//! issue: 10129
//! notes: Harvested from the #10129 review (rev-m77). The block-body spelling of the nested return.
module Conf;
// trace: the inner `return s` has a Sq at the slot () -> IShape's return type IShape; it converts by boxing (5.1, 8.6); Area is 3 * 3 = 9.

public interface IShape
  method Area(): int;
end IShape;

public record Sq(S: int): IShape
  public method Area(): int => S * S;
end Sq;

public class Program
  public static method Main()
    var s := new Sq(3);
    var i: () -> () -> IShape := lambda() => do return lambda() => do return s; end; end;
    Console.WriteLine(i()().Area());
  end Main;
end Program;
