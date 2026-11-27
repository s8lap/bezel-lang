//! case: l2_15_9900
//! doc: stdlib
//! section: 2.15
//! title: a value-like choice written by Binary.ToBytes is read back by Binary.Parse with its payload intact
//! rule: `Parse<T>` requires an `IDeserializable`-conforming **value-type** target — a record, enum, or value-like choice
//! cites: 2.15, 2.14, 9.8, 35.4
//! expect: run
//! stdout: 600
//! notes: Harvested from the #2349 review (r43-rev-c116-f6-ff1, n5d_choice_binary_bound_const_bytes). `Msg`
//!   is a value-like choice (a string payload) conforming to both serialization interfaces, so it is an
//!   admitted `Parse<T>` target. `ToBytes` returns an owned buffer bound with `using var` (stdlib 2.15:
//!   "The results are fresh productions"); each `Parse` reads the whole document back through the type's
//!   synthesized Deserialize, which reads what the synthesized Serialize wrote (language spec 9.8), so
//!   the case is `Text` with "hey", length 3. 200 iterations: 600.
module Conf;

import System.Serialization;

public choice Msg: ISerializable, IDeserializable
  Text(s: string),
  Empty;
end Msg;

public class Program
  public static method Main()
    var total := 0;
    var x := Msg.Text("hey");
    using var b := Binary.ToBytes(x);
    for var i in 0 ..< 200 do
      var m := Binary.Parse<Msg>(b.AsReadOnlySpan());
      total := total + (case m of Text(var s) => s.Length, Empty => 0);
    end;
    Console.WriteLine(total);
  end Main;
end Program;
