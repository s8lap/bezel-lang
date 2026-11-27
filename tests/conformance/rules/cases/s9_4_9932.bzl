//! case: s9_4_9932
//! doc: spec
//! section: 9.4
//! title: a block-bodied lambda returning the receiver on several paths returns it on each
//! rule: captures the fixed receiver value by copy, taken at the closure's formation into its heap capture cell
//! cites: 9.4, 27.3
//! expect: run
//! output: 9
//!   9
//! notes: Harvested from the #9560 review (r43-rev-m246-9560, p5_block_multi). Both `return this;` statements of
//!   the block lambda return the captured receiver copy, so `Pick(true)()` and `Pick(false)()` both give
//!   Age 9.
module Conf;

public record N(Age: int)
  public method Pick(flag: bool): () -> N
    return lambda() => do
      if flag then
        return this;
      end;
      return this;
    end;
  end Pick;
end N;

public class Program
  public static method Main()
    var n := new N(9);
    Console.WriteLine(n.Pick(true)().Age);
    Console.WriteLine(n.Pick(false)().Age);
  end Main;
end Program;
