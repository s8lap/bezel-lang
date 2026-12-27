//! case: s15_4_7995
//! doc: spec
//! section: 15.4
//! title: AddRange from a named array of arrays is admitted
//! rule: bind the source first
//! cites: 15.4, 41.1
//! expect: run
//! output: 2
//! issue: 11624
module Conf;

public class Program
  static method Rows(): owned Array<Array<int>> => [[1, 2], [3]];

  public static method Main()
    using var rows := Rows();
    using var ws := new Array<Array<int>>();
    ws.AddRange(rows);
    Console.WriteLine(ws[0].Count);
  end Main;
end Program;
