//! case: l2_15_9959
//! doc: stdlib
//! section: 2.15
//! title: a JSON object read with a HasMoreElements() loop over ReadFieldName() stops at the closing brace
//! rule: consumers use `HasMoreElements()` with `ReadFieldName()`: `HasMoreElements()` is true while a
//!   field name follows and false at the closing `}`, and `ReadFieldName()` there raises
//!   `SerializationException` naming the construct.
//! cites: 2.14
//! expect: run
//! stdout: 3 6
//! issue: 9959
//! notes: v0.362 clarification (#9959, ruled 2026-12-01): HasMoreElements() answers for the innermost
//!   open container, object or array. Hand trace: three fields a, b, c with values 1, 2, 3.
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    using var d := new JsonDeserializer("{\"a\":1,\"b\":2,\"c\":3}");
    _ := d.BeginObject();
    var n := 0;
    var sum := 0;
    while d.HasMoreElements() do
      _ := d.ReadFieldName();
      sum += d.ReadInt();
      n += 1;
    end while;
    d.EndObject();
    Console.WriteLine($"{n} {sum}");
  end Main;
end Program;
