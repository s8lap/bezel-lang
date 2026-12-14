
module LibG;
public interface IFace
  method WriteInt(value: long);
end IFace;
public class GBase<T>
  public method WriteInt(value: T) Console.WriteLine("int"); end WriteInt;
end GBase;
