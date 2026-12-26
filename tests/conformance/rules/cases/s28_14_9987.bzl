//! case: s28_14_9987
//! doc: spec
//! section: 28.14
//! title: the freeze on a captured source lifts at a catch arm's do-block end
//! rule: The bound is exact in both directions: after `L`'s scope exits the sources
//!   are unfrozen, because `L` is disposed at that scope end
//!   ([§28.10](#sec-using-var)) and *Quiescence* below admits no invocation
//!   after disposal completes — bounding `L` in a `do … end` block
//!   ([§21.6](#sec-do-end-blocks)) is therefore the sanctioned way to transfer
//!   a captured source out afterwards
//! cites: 28.14, 28.10, A.7
//! expect: run
//! stdout: ok
//! issue: 7588
//! notes: Harvested from the #7588 review (r44-n04-parser's
//!   s28_14_catch_arm_do_block_lift_7588). The ADMITTING TWIN of #7588's
//!   regression row: the `using var` that bounds the `scoped` callback lives
//!   in a catch arm's `do … end` block, so its scope exit is that block's end
//!   and the move of the captured source after the block is admitted. The
//!   rejecting twin (the move inside the block, where the freeze still
//!   applies) is the gtest row
//!   tests/ownership/catch_arm_do_block_scope_end_7588_test.cpp.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The `using var run` that bounds the `scoped` callback is declared in
// the catch arm's `do … end` block, so `L`'s scope is that block. The block
// closes before `Program.Sink(move res);`, so by then `L`'s scope has exited
// and the captured source `res` is unfrozen: the move is admitted and the
// program runs to its last line.

public class Res
  public method Ping() end Ping;
  destructor end;
end Res;

class Runner
  private scoped _cb: (() -> ())?;
  public constructor(scoped cb: () -> ()) _cb := cb; end;
  destructor end;
end Runner;

public class Program
  public static method Sink(owned x: Res) x.Dispose(); end Sink;
  public static method Main(): int
    var res := new Res();
    try
      throw new ArgumentException("boom");
    catch ArgumentException
      => do
           using var run := new Runner(lambda() => res.Ping());
         end
    end try;
    Program.Sink(move res);
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
