//! case: s3_2_9975
//! doc: spec
//! section: 3.2
//! title: a generic choice built from a [2]T local keeps its strings at T = string
//! rule: A value type is copied on assignment; each variable holds an independent
//!   value.
//! cites: 35.3, 15.1
//! expect: run
//! stdout: 1380
//! issue: 11208
//! notes: issue 11208
module Conf;
import System;
public choice G<T>
  A(X: [2]T),
  N;
end G;
public class Program
  static method Mk<T>(a: T): G<T>
    var l: [2]T := [a, a];
    return G<T>.A(l);
  end Mk;
  public static method Main(): int
    var n := 0;
    for var i in 0..<200 do
      var c := Mk<string>("s" + i.ToString());
      n := n + (case c of A(x) => x[0].Length + x[1].Length, N => 0);
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
