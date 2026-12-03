//! case: s26_5_1_2025
//! doc: spec
//! section: 26.5.1
//! title: two same-head blocks both satisfied by a doubly-bounded type parameter are ambiguous
//! rule: the candidates are equally specific
//! cites: 26.5.1, 26.5
//! expect: reject
//! diagnostic: ambiguous
//! notes: Harvested from the #10197 review (rev-c69, probe h7); records stand in for the review's class so the array literal carries no ownership.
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
  public static method G<T>(xs: Array<T>): string where T: IA, IO
    return xs.Which();
  end G;
end Probe;

public class Program
  public static method Main()
    var c: Array<RC> := [new RC()];
    Console.WriteLine(Probe.G(c));
  end Main;
end Program;
