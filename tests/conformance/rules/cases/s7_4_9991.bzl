//! case: s7_4_9991
//! doc: spec
//! section: 7.4
//! title: a narrowed DateTime? is admitted as the key of a DictionaryEntry
//! rule: Narrowing also applies after early return
//! cites: 7.4
//! expect: run
//! output: 2020
//!   1
//! notes: stdlib §4.8 declares the record. rv-10914 probe d_dtnar (#10916).
module Conf;
import System;
import System.Collections;
public class Program
  static method Nd(): DateTime? => new DateTime(2020, 1, 1);
  public static method Main(): int
    var n: DateTime? := Program.Nd();
    if n is null then return 1; end if;
    var a := new DictionaryEntry<DateTime, int>(n, 1);
    Console.WriteLine(a.Key.Year);
    Console.WriteLine(a.Value);
    return 0;
  end Main;
end Program;
