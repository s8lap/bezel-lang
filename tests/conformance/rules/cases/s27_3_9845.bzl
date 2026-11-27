//! case: s27_3_9845
//! doc: spec
//! section: 27.3
//! title: a block lambda with two returns converts a record to an interface slot
//! rule: the body is typed, and its inferred return type must equal the target's return slot or
//!   implicitly convert to it
//! cites: 27.3, 11.2
//! expect: run
//! output: N8
//!   N2
//! notes: Harvested from the #9622 review (r43-rev-c134-9622, g1_block_multi_return_iface). Both
//!   returns have type N, so the inferred return type is N, which converts to the interface slot IShow
//!   it implements; the two calls print N8 and N2. The program leaks a 24-byte box; only the printed
//!   lines are pinned.
module Conf;

public interface IShow
  method Show(): string;
end IShow;

public record N(Age: int): IShow
  public method Show(): string => "N" + Age.ToString();
end N;

public class Program
  static method Mk(n: N): () -> IShow
    return lambda() => do
      if n.Age > 5 then return n; end;
      return n;
    end;
  end Mk;

  public static method Main()
    Console.WriteLine(Mk(new N(8))().Show());
    Console.WriteLine(Mk(new N(2))().Show());
  end Main;
end Program;
