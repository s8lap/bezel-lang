//! case: s26_5_1_2026
//! doc: spec
//! section: 26.5.1
//! title: a type parameter bounded by IA satisfies only the IA block, so the call is not ambiguous
//! rule: with block-level `where` clauses satisfied by the arguments inferred from the receiver
//! cites: 26.5.1
//! expect: run
//! output: array-ia
//! notes: Harvested from the #10197 review (rev-c69, probe h7b); admitting twin of s26_5_1_2025.
module Conf;

import System;
import System.Collections.Generic;

public interface IA
  method A(): int;
end IA;

public interface IO
  method O(): int;
end IO;

public record RC: IA, IO
  public method A(): int => 1;
  public method O(): int => 2;
end RC;

extension Array<E> where E: IA
  public method Which(): string return "array-ia"; end Which;
end extension;

extension Array<E> where E: IO
  public method Which(): string return "array-io"; end Which;
end extension;

public class Probe
  public static method G<T>(xs: Array<T>): string where T: IA
    return xs.Which();
  end G;
end Probe;

public class Program
  public static method Main()
    var c: Array<RC> := [new RC()];
    Console.WriteLine(Probe.G(c));
  end Main;
end Program;
