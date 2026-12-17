//! case: l2_15_9960
//! doc: stdlib
//! section: 2.15
//! title: ReadFieldName() at a JSON object's closing brace raises SerializationException
//! rule: consumers use `HasMoreElements()` with `ReadFieldName()`: `HasMoreElements()` is true while a
//!   field name follows and false at the closing `}`, and `ReadFieldName()` there raises
//!   `SerializationException` naming the construct.
//! cites: 2.14
//! expect: run
//! stdout: raised
//! issue: 9959
//! notes: v0.362 clarification (#9959). The message's wording is not checked; only the exception type.
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    using var d := new JsonDeserializer("{}");
    _ := d.BeginObject();
    try
      _ := d.ReadFieldName();
      Console.WriteLine("read");
    catch
      var ex: SerializationException => Console.WriteLine("raised");
    end try;
  end Main;
end Program;
