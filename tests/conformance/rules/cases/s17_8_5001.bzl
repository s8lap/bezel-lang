//! case: s17_8_5001
//! doc: spec
//! section: 17.8
//! title: an expression body disposes an `owned` parameter through `!!`
//! rule: The null-forgiving operator preserves ownership: if `x` has ownership state
//!   owned (a moved-from-after-this read pattern applies to the result, just as
//!   for a plain owned read), `x!` is owned; if `x` is borrowed, `x!` is
//!   borrowed with the same source. … Over a named owned binding, `x!` is
//!   therefore classified by its position exactly as the bare read `x` is
//!   (§36.4).
//! cites: 17.8, 36.4, 37.3
//! expect: run
//! output: drop
//!   end
//! notes: the `!` is transparent to the classification, so `p!!` names the owned
//!     binding and is a receiver §37.3 admits; r49-11139
//!     corpus-candidates/cand_exprbody_double_bang.bzl.
module Conf;

public class I
  destructor
    Console.WriteLine("drop");
  end destructor;
end I;

public class X
  public static method Q(): owned OwningArray<I>? => [new I()];
  public static method Make(): owned OwningArray<I> => [new I()];
  public static method M(owned p: OwningArray<I>?): () => p!!.Dispose();
end X;

public class Program
  public static method Main(): int
    X.M([new I()]);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
