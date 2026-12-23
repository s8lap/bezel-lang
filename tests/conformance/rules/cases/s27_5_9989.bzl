//! case: s27_5_9989
//! doc: spec
//! section: 27.5
//! title: a lambda captures the wide await-for variable of an async iterator, abandoned or drained
//! rule: Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 27.5, 30.7, 29.7
//! expect: run
//! output: 85\n4175\n4250\n7340
//! notes: Trace: per i < 10 the elements are 4+i, 400+2i, 3+i, 300+2i; the four lines take the first 1..4 elements of each.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public record SBox(Value: string);
public record Outer(I: SBox, N: int);
public class C
  static method MkF(i: int): () -> int return lambda() => i; end MkF;
  static async method Gen(i: int, k: () -> int): IAsyncEnumerable<int>
    using var ch := new Channel<Outer>();
    using var tx := ch.NewSender();
    tx.Send(new Outer(new SBox($"abc{i}"), i));
    tx.Send(new Outer(new SBox($"de{i}"), i));
    ch.Close();
    await for var b in ch.ReceiveAll() do
      yield return b.I.Value.Length + b.N;
      var f := lambda(): int => b.I.Value.Length * 100 + k();
      await Task.Delay(0);
      yield return f() + b.N;
    end for;
  end Gen;
  static async method R(i: int, m: int): Task<int>
    var t := 0; var c := 0;
    await for var x in Gen(i, MkF(i)) do
      t := t + x; c := c + 1;
      if c >= m then break; end if;
    end for;
    return t;
  end R;
  public static async method Main(): Task<int>
    for var m in 1..4 do
      var t := 0;
      for var i in 0..<10 do t := t + await R(i, m); end for;
      Console.WriteLine(t);
    end for;
    return 0;
  end Main;
end C;
