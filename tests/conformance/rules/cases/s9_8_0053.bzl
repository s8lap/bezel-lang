//! case: s9_8_0053
//! doc: spec
//! section: 9.8
//! title: a nullable string element is admitted in a borrowing collection component
//! rule: The collection's slots own or copy what the reader produces. A borrowing collection (`Array<T>`) admits value types, `string` and `string?`
//! cites: 9.8, 28.11, 3.6
//! expect: accept
//! issue: 8510
module Conf;

public class Doc: ISerializable, IDeserializable
  public owned Tags: Array<string?>;

  public constructor(owned tags: Array<string?>)
    Tags := tags;
  end constructor;
end Doc;
