//! case: l4_8_7806
//! doc: stdlib
//! section: 4.8
//! title: a user record with Key and Value passed to one-argument Dictionary.Add is not an entry: rejected
//! rule: The entry-shaped `ICollection<DictionaryEntry<K, V>>` forms
//! cites: 4.8, 5.1
//! expect: reject
//! diagnostic: convertible
module Conf;

public record Foo(Key: int, Value: int);

public class Program
  public static method Main(): int
    var d := new Dictionary<Object, int>(); var u := new Foo(1, 2); d.Add(u);
    return 0;
  end Main;
end Program;
