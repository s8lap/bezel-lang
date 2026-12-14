
module LibV;
public class VBase
  public virtual method WriteInt(value: long) Console.WriteLine("vbase-int"); end WriteInt;
  public virtual method WriteUInt(value: ulong) Console.WriteLine("uint"); end WriteUInt;
  public virtual method WriteFloat(value: double) Console.WriteLine("float"); end WriteFloat;
  public virtual method WriteDecimal(value: decimal) Console.WriteLine("dec"); end WriteDecimal;
  public virtual method WriteBool(value: bool) Console.WriteLine("bool"); end WriteBool;
  public virtual method WriteString(value: string) Console.WriteLine("vbase-str:" + value); end WriteString;
  public virtual method WriteChar(value: char) Console.WriteLine("char"); end WriteChar;
  public virtual method WriteNull() Console.WriteLine("null"); end WriteNull;
  public virtual method BeginObject(fieldCount: int) Console.WriteLine("bo"); end BeginObject;
  public virtual method WriteFieldName(name: string) Console.WriteLine("fn"); end WriteFieldName;
  public virtual method EndObject() Console.WriteLine("eo"); end EndObject;
  public virtual method BeginArray(elementCount: int) Console.WriteLine("ba"); end BeginArray;
  public virtual method EndArray() Console.WriteLine("ea"); end EndArray;
end VBase;
