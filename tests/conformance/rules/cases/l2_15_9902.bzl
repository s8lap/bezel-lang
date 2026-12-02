//! case: l2_15_9902
//! doc: stdlib
//! section: 2.15
//! title: a binary ReadInt where the next value is a string raises SerializationException
//! rule: Malformed input, type mismatches (a `ReadInt` when the next token is a string), and depth-limit violations raise `SerializationException`
//! cites: 2.15
//! expect: run
//! stdout: raised
//! issue: 9944
//! notes: Harvested from rev-m99 (cc_readint_on_string_raises). Prints "raised" iff the read raised SerializationException; the 8-byte string keeps a garbage LE64 read from truncating instead.
module Conf;
// trace: the stream holds one string value; ReadInt finds a string token, a type mismatch the quoted sentence says raises SerializationException, so the catch arm prints raised.
import System.Serialization;

public class Program
  public static method Main()
    using var s := new BinarySerializer();
    s.WriteString("abcdefgh");
    using var b := s.ToBytes();
    using var d := new BinaryDeserializer(b.AsReadOnlySpan());
    try
      var x := d.ReadInt();
      Console.WriteLine($"read {x}");
    catch
      var e: SerializationException => Console.WriteLine("raised")
    end;
  end Main;
end Program;
