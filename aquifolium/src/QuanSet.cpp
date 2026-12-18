/*
 * OpenHydroQual - Environmental Modeling Platform
 * Copyright (C) 2025 EnviroInformatics, LLC
 * 
 * This file is part of OpenHydroQual.
 * 
 * OpenHydroQual is free software: you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 * 
 * If you use this file in a commercial product, you must purchase a
 * commercial license. Contact arash.massoudieh@enviroinformatics.co for details.
 */


#include "QuanSet.h"
#include <string>
#include "Object.h"
#include "System.h"
#include <json/json.h>
#include <list>

#include <QDebug>


#ifdef Q_JSON_SUPPORT
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QJsonArray>
#endif // Qt_version


QuanSet::QuanSet() : unordered_map<string, Quan>()
{
    parent = nullptr;
}

QuanSet::~QuanSet() 
{
    unordered_map<string, Quan>::clear();
    quantity_order.clear(); 
}

QuanSet::QuanSet(Json::ValueIterator& object_types)
{
    parent = nullptr;
    Name() = object_types.key().asString();
    //qDebug()<<"Name: " << QString::fromStdString(Name());
    ObjectType = "Entity";
	BlockLink = blocklink::entity;
	for (Json::ValueIterator it=object_types->begin(); it!=object_types->end(); ++it)
    {
        if (it.key()=="icon")
        {
            IconFileName() = (*it)["filename"].asString();
            if ((*it).isMember("gradient"))
                IconGradient() = (*it)["gradient"].asString();
        }
		else if (it.key()=="typecategory")
			typecategory = (*object_types)[it.key().asString()].asString();
        else if (it.key()=="normalizing_quantity")
        {
            normalizing_quantity = (*object_types)[it.key().asString()].asString();
        }
        else if (it.key()=="type")
        {
			string _type = (*object_types)[it.key().asString()].asString();
			if (_type == "block")
			{
				BlockLink = blocklink::block;
				ObjectType = "Block";
			}
			else if (_type == "link")
			{
				BlockLink = blocklink::link;
				ObjectType = "Connector";
			}
			else if (_type == "source")
			{
				BlockLink = blocklink::source;
				ObjectType = "Source";
			}
            else if (_type == "Reaction")
            {
                BlockLink = blocklink::reaction;
                ObjectType = "Reaction";
            }
            else if (_type == "composite")
            {
                BlockLink = blocklink::composite;
                ObjectType = "Composite";
            }
            else
			{
				BlockLink = blocklink::entity;
				ObjectType = "Entity";
			}
        }
		else if (it.key()=="description")
        {
            description = (*object_types)[it.key().asString()].asString();
        }
        else if (it.key()=="members")
        {
            for (Json::ValueIterator mb=it->begin(); mb!=it->end(); ++mb)
            {
                CompositeMember member;
                member.type = (*mb)["type"].asString();
                if (mb->isMember("dx")) member.dx = aquiutils::atof((*mb)["dx"].asString());
                if (mb->isMember("dy")) member.dy = aquiutils::atof((*mb)["dy"].asString());
                if (mb->isMember("_width")) member.width = aquiutils::atof((*mb)["_width"].asString());
                if (mb->isMember("_height")) member.height = aquiutils::atof((*mb)["_height"].asString());
                if (member.type.empty())
                    AppendError(mb.key().asString(),"QuanSet","Constructor","Member '" + mb.key().asString() + "' of composite '" + Name() + "' has no 'type'",18022);
                else
                    members[mb.key().asString()] = member;
            }
        }
        else if (it.key()=="internal_links")
        {
            for (Json::ValueIterator ln=it->begin(); ln!=it->end(); ++ln)
            {
                CompositeInternalLink link;
                link.type = (*ln)["type"].asString();
                link.from = (*ln)["from"].asString();
                link.to = (*ln)["to"].asString();
                if (link.type.empty() || link.from.empty() || link.to.empty())
                    AppendError(ln.key().asString(),"QuanSet","Constructor","Internal link '" + ln.key().asString() + "' of composite '" + Name() + "' requires 'type', 'from' and 'to'",18023);
                else
                    internal_links[ln.key().asString()] = link;
            }
        }
        else if (it.key()=="external_links")
        {
            for (Json::ValueIterator pt=it->begin(); pt!=it->end(); ++pt)
            {
                CompositePort port;
                if (pt->isMember("from")) port.from = (*pt)["from"].asString();
                if (pt->isMember("to")) port.to = (*pt)["to"].asString();
                external_links[pt.key().asString()] = port;
            }
        }
        else
        {
            if (it->size()!=0)
            {
                //qDebug()<<QString::fromStdString(it.key().asString());
                //qDebug()<<QString::fromStdString(it.key().asString());
                Quan Q(it);
                //qDebug()<<"Appending" << QString::fromStdString(it.key().asString());
                Append(it.key().asString(),Q);
                //qDebug()<<"Appended";
                //qDebug()<<QString::fromStdString(Q.ToString());
            }
            else {
                AppendError(it.key().asString(),"QuanSet","Constructor","Syntax error in '" + it.key().asString(),18021);
            }
        }
    }
    if (this->count("name")==0)
    {
        Quan Q;
        Q.SetName("name");
        Q.SetType(Quan::_type::string);
        Q.Description() = "Name";
        Q.Delegate() = "String";
        Q.AskFromUser() = true;
        Append("name",Q);
    }
    // jsoncpp orders object keys alphabetically, so "members" is parsed after the
    // entries that refer to it. Cross-check the references only once the whole
    // type has been read.
    if (ObjectType == "Composite")
    {
        if (members.size()==0)
            AppendError(Name(),"QuanSet","Constructor","Composite '" + Name() + "' declares no members",18024);
        for (map<string, CompositeInternalLink>::iterator it=internal_links.begin(); it!=internal_links.end(); it++)
        {
            if (members.count(it->second.from)==0)
                AppendError(Name(),"QuanSet","Constructor","Internal link '" + it->first + "' of composite '" + Name() + "' starts at undeclared member '" + it->second.from + "'",18025);
            if (members.count(it->second.to)==0)
                AppendError(Name(),"QuanSet","Constructor","Internal link '" + it->first + "' of composite '" + Name() + "' ends at undeclared member '" + it->second.to + "'",18025);
        }
        for (map<string, CompositePort>::iterator it=external_links.begin(); it!=external_links.end(); it++)
        {
            if (it->second.from!="" && members.count(it->second.from)==0)
                AppendError(Name(),"QuanSet","Constructor","External link entry '" + it->first + "' of composite '" + Name() + "' refers to undeclared member '" + it->second.from + "'",18026);
            if (it->second.to!="" && members.count(it->second.to)==0)
                AppendError(Name(),"QuanSet","Constructor","External link entry '" + it->first + "' of composite '" + Name() + "' refers to undeclared member '" + it->second.to + "'",18026);
        }
        for (unordered_map<string, Quan>::iterator it=begin(); it!=end(); it++)
            for (map<string,string>::const_iterator mp=it->second.ApplyTo().cbegin(); mp!=it->second.ApplyTo().cend(); mp++)
            {
                vector<string> target = aquiutils::split(mp->first,'#');
                if (target.size()!=2)
                    AppendError(Name(),"QuanSet","Constructor","Mapping target '" + mp->first + "' of composite '" + Name() + "' must have the form <member>#<quantity>",18027);
                else if (members.count(target[0])==0 && internal_links.count(target[0])==0)
                    AppendError(Name(),"QuanSet","Constructor","Mapping target '" + mp->first + "' of composite '" + Name() + "' refers to undeclared member or internal link '" + target[0] + "'",18027);
            }
    }
    if (ObjectType == "Block" || ObjectType == "Composite")
    {
        if (this->count("x")==0)
        {
            Quan Q;
            Q.SetName("x");
            Q.SetType(Quan::_type::value);
            Q.Description() = "x";
            Q.Default() = "900";
            Q.AskFromUser() = true;
            Q.Delegate() = "ValueBox";
            Append("x",Q);
        }
        if (this->count("y")==0)
        {
            Quan Q;
            Q.SetName("y");
            Q.SetType(Quan::_type::value);
            Q.Description() = "y";
            Q.Default() = "900";
            Q.AskFromUser() = true;
            Q.Delegate() = "ValueBox";
            Append("y",Q);
        }
        if (this->count("_width")==0)
        {
            Quan Q;
            Q.SetName("_width");
            Q.SetType(Quan::_type::value);
            Q.Description() = "_width";
            Q.Default() = "200";
            Q.AskFromUser() = true;
            Q.Delegate() = "ValueBox";
            Append("_width",Q);
        }
        if (this->count("_height")==0)
        {
            Quan Q;
            Q.SetName("_height");
            Q.SetType(Quan::_type::value);
            Q.Description() = "_height";
            Q.Default() = "200";
            Q.AskFromUser() = true;
            Q.Delegate() = "ValueBox";
            Append("_height",Q);
        }

    }
    //qDebug()<<QString::fromStdString(Name())<< " Done!";
}

QuanSet::QuanSet(const QuanSet& other) : unordered_map<string, Quan>(other)
{
	iconfilename = other.iconfilename;
	icongradient = other.icongradient;
    description = other.description;
    BlockLink = other.BlockLink;
	ObjectType = other.ObjectType;
    name = other.name;
	typecategory = other.typecategory;
    quantity_order = other.quantity_order;
    members = other.members;
    internal_links = other.internal_links;
    external_links = other.external_links;
    normalizing_quantity = other.normalizing_quantity;
    parent = nullptr;


}

QuanSet& QuanSet::operator=(const QuanSet& rhs)
{
    if (this == &rhs) return *this; // handle self assignment
    name = rhs.name;
    unordered_map<string, Quan>::operator=(rhs);
    iconfilename = rhs.iconfilename;
    icongradient = rhs.icongradient;
    description = rhs.description;
    BlockLink = rhs.BlockLink;
	ObjectType = rhs.ObjectType;
	typecategory = rhs.typecategory;
    quantity_order = rhs.quantity_order;
    members = rhs.members;
    internal_links = rhs.internal_links;
    external_links = rhs.external_links;
    normalizing_quantity = rhs.normalizing_quantity;
    parent = nullptr;
    generations_bound = false;   // map nodes may be fresh, unbound copies
    return *this;
}

bool QuanSet::Append(const string &s, const Quan &q)
{
    if (Find(s))
    {
        AppendError(Name(),"QuanSet","Append","In " + Name() + ": Quantity " + s + " Already exists!",2001);
        return false;
    }
    else
    {
        //qDebug()<<QString::fromStdString(q.ToString());
        unordered_map<string,Quan>::operator[](s) = q;
        if (parent)
            at(s).SetParent(this->parent);
        //qDebug()<<"Done!";
        quantity_order.push_back(s);
        //qDebug()<<"Done!";
        return true;
    }

}

void QuanSet::Append(QuanSet &qset)
{

    for (unordered_map<string, Quan>::iterator it = qset.begin(); it!=qset.end(); it++)
    {
    #ifdef Debug_mode
    ShowMessage(it->second.GetName() + "  " + qset[it->first].GetName() + "  " + it->first);
    #endif // Debug_mode
        Append(it->second.GetName(),qset[it->first]);
    }

}

Quan& QuanSet::missingQuanDummy()
{
    static thread_local Quan s_missing;
    s_missing = Quan();   // reset: a previous miss's writes don't leak
    return s_missing;
}

Quan& QuanSet::operator[] (const string &s)
{
    if (!Find((s)))
    {
        last_error = "Variable " + s + " does not exist!";
        return missingQuanDummy();
    }
    else
        return at(s);
}

Quan& QuanSet::GetVar(const string &s)
{
    if (!Find(s))
    {
        AppendError(Name(),"QuanSet","GetVar","Variable " + s + " does not exist!",2001);
        return missingQuanDummy();
    }
    else
        return at(s);
}

Quan* QuanSet::GetVar(int i)
{
    if (int(size())<=i)
    {
        AppendError(Name(),"QuanSet","GetVar","Variable " + aquiutils::numbertostring(i) + " does not exist!",2001);
        return nullptr;
    }
    else
    {
        int j=0;
        for (unordered_map<string,Quan>::iterator it=begin(); it!=end(); it++)
        {
            if (j==i)
                return &it->second;
            j++;
        }
        return nullptr;
    }
}

void QuanSet::UnUpdateAllValues()
{
    // Once bound (System::BindQuanGenerations, at the start of a solve), one
    // increment stales every cached value in this set: no stamp in it can equal
    // the new generation. Members added after binding are bound first. Before
    // binding (GUI editing, loading) the members' stamps are flags, cleared one
    // by one as before.
    if (generations_bound && size() != bound_size)
        BindGenerations();
    if (!generations_bound)
        for (unordered_map<string, Quan>::iterator it = begin(); it != end(); it++)
            it->second.Set_Value_Update(false);
    ++(*generation_cell);
}

void QuanSet::BindGenerations()
{
    const unsigned long long* cell = generation_cell.get();
    for (unordered_map<string, Quan>::iterator it = begin(); it != end(); it++)
        it->second.BindGeneration(cell);
    generations_bound = true;
    bound_size = size();
}

Quan* QuanSet::GetVarAskable(int i)
{
    int j=0;
    for (unordered_map<string,Quan>::iterator it=begin(); it!=end(); it++)
    {
        if (j==i && it->second.AskFromUser() && !it->second.WhenCopied())
           return &it->second;


        if (it->second.AskFromUser() && !it->second.WhenCopied()) j++;

    }

    AppendError(Name(),"QuanSet","GetVar","Variable " + aquiutils::numbertostring(i) + " does not exist or is not askable!",2001);
    return nullptr;

}

unsigned long QuanSet::AskableSize()
{
    unsigned int j=0;
    for (unordered_map<string,Quan>::iterator it=begin(); it!=end(); it++)
    {
        if (it->second.AskFromUser() && !it->second.WhenCopied() ) j++;
    }
    return j;
}

string QuanSet::ToString(int _tabs) const
{
    string out = aquiutils::tabs(_tabs) + name + ":\n";
    out += aquiutils::tabs(_tabs) + "{\n";
    if (BlockLink == blocklink::block)
        out += aquiutils::tabs(_tabs+1) + "type: block\n";
    else if (BlockLink == blocklink::link)
        out += aquiutils::tabs(_tabs+1) + "type: link\n";

    if (iconfilename!="")
    {
        out += aquiutils::tabs(_tabs+1) + "icon: {\n";
        out += aquiutils::tabs(_tabs+2) + "filename: " + iconfilename + "\n";
        out += aquiutils::tabs(_tabs+1) + "}\n";
    }


    for (unordered_map<string,Quan>::const_iterator it=begin(); it!=end(); it++)
    {
        out += at(it->first).ToString(_tabs+1) + "\n";
    }

    out += aquiutils::tabs(_tabs) + "}\n";
    return out;
}


void QuanSet::ShowMessage(const string &msg)
{
    if (parent)
        if (parent->Parent())
            if (!parent->Parent()->IsSilent()) cout<<msg<<std::endl;
}

void QuanSet::SetAllParents()
{
    for (unordered_map<string,Quan>::iterator it=begin(); it!=end(); it++)
        at(it->first).SetParent(parent);
}

bool QuanSet::AppendError(const string &objectname, const string &cls, const string &funct, const string &description, const int &code)
{
    if (!parent)
        return false;
    if (!parent->Parent())
        return false;
#pragma omp critical (appenderror)
    parent->Parent()->errorhandler.Append(objectname,cls,funct,description,code);
    return true;
}

SafeVector<TimeSeries<timeseriesprecision>*> QuanSet::GetTimeSeries(bool onlyprecip)
{

    SafeVector<TimeSeries<timeseriesprecision>*> out;
    for (unordered_map<string,Quan>::iterator it=begin(); it!=end(); it++)
    {
        if (at(it->first).GetType() == Quan::_type::timeseries && at(it->first).GetTimeSeries()!=nullptr && !onlyprecip)
            out.push_back(at(it->first).GetTimeSeries());
    }
    for (unordered_map<string, Quan>::iterator it = begin(); it != end(); it++)
    {
        if (at(it->first).GetType() == Quan::_type::prec_timeseries && at(it->first).GetTimeSeries() != nullptr)
            out.push_back(at(it->first).GetTimeSeries());
    }
    return out;
}

SafeVector<string> QuanSet::QuanNames()
{
    SafeVector<string> out;
    for (unordered_map<string,Quan>::iterator it=begin(); it!=end(); it++)
        out.push_back(it->first);
    return out;
}

bool QuanSet::DeleteConstituentRelatedProperties(const string &constituent_name)
{
    bool out = false;

    unordered_map<string,Quan>::iterator it=begin();
    while (it != end() ) {
        if (aquiutils::contains(it->first,":"))
        {
            if (aquiutils::split(it->first,':')[0] == constituent_name)
            {   it = erase(it);
                out = true;
            }
            else
                ++it;
        }
        else {
            ++it;
        }
    }
    return out;
}

#ifdef Q_JSON_SUPPORT
QStringList QuanSet::QQuanNames()
{
    QStringList out;
    for (map<string,Quan>::iterator it=begin(); it!=end(); it++)
        out<< QString::fromStdString(it->first);
    return out;
}

QuanSet::QuanSet(QJsonObject& object_types)
{
	parent = nullptr;
    //qDebug() << object_types;
	Name() = object_types.keys()[0].toStdString();
	ObjectType = "Entity";
	BlockLink = blocklink::entity;
	QStringList keys = object_types.keys();
    //qDebug() << keys;
    //qDebug() << object_types[keys[0]] << endl;
	//for each (QJsonObject it in object_types.value(object_types.keys()[0]).toArray())
	//{
		//qDebug() << it.value;
		/*if (it.key() == "icon")
			IconFileName() = it.value["filename"].asString();
		else if (it.key() == "typecategory")
			typecategory = (*object_types)[it.key().toStdString].asString();
		else if (it.key() == "type")
		{
			string _type = (*object_types)[it.key().asString()].asString();
			if (_type == "block")
			{
				BlockLink = blocklink::block;
				ObjectType = "Block";
			}
			else if (_type == "link")
			{
				BlockLink = blocklink::link;
				ObjectType = "Connector";
			}
			else if (_type == "source")
			{
				BlockLink = blocklink::source;
				ObjectType = "Source";
			}
			else
			{
				BlockLink = blocklink::entity;
				ObjectType = "Entity";
			}
		}
		else if (it.key() == "description")
			description = (*object_types)[it.key().asString()].asString();
		else
		{
			//cout<<it.key().asString()<<endl;
			Quan Q(it);
			Append(it.key().asString(), Q);
		}
	*/
	//}
}


#endif
string QuanSet::toCommand()
{
    string s;
    int i=0;
    for (unordered_map<string,Quan>::iterator it=begin(); it!=end(); it++)
    {
        if (it->second.AskFromUser())
        {
            if (i!=0) s += ",";
            s += it->second.toCommand();
            i++;
        }
    }
    return s;
}

string QuanSet::toCommandSetAsParam()
{
    string s;
    int i=0;
    for (unordered_map<string,Quan>::iterator it=begin(); it!=end(); it++)
    {
        if (it->second.AskFromUser())
        {
            if (it->second.GetParameterAssignedTo()!="")
            {
                if (i>0) s+= "\n";
                s+="setasparameter; object= " + at("name").GetProperty() + ", parametername= "  + it->second.GetParameterAssignedTo() + ", quantity= " + it->second.GetName();
                i++;
            }

        }
    }
    return s;
}


vector<string> QuanSet::quantitative_variable_list()
{
    vector<string> s;
    for (unordered_map<string,Quan>::iterator it=begin(); it!=end(); it++)
    {
        if (it->second.GetType() == Quan::_type::value || it->second.GetType() == Quan::_type::balance || it->second.GetType() == Quan::_type::constant || it->second.GetType() == Quan::_type::timeseries || it->second.GetType() == Quan::_type::expression || it->second.GetType() == Quan::_type::source)
        {
            s.push_back(it->second.GetName());
        }
    }
    return s;

}

bool QuanSet::RenameProperty(const string &oldname, const string &newname)
{
    RenameQuantity(oldname, newname);
    unordered_map<string,Quan>::iterator i = find(oldname);

    if (i != end())
    {
      Quan value = i->second;
      value.SetName(newname);
      erase(i);
      DeleteInQuantityOrder(oldname);
      value.RenameQuantity(oldname,newname);
      return Append(newname, value);
    }
    else
        return false;


}

bool QuanSet::RenameInQuantityOrder(const string &oldname, const string &newname)
{
    for (unsigned int i=0; i<quantity_order.size(); i++)
        if (quantity_order[i]==oldname)
        {
            quantity_order[i]=newname;
            return true;
        }
    return false;
}

bool QuanSet::DeleteInQuantityOrder(const string& oldname)
{
    bool out = false;
    vector<string> new_quantity_order;
    for (unsigned int i = 0; i < quantity_order.size(); i++)
    {
        if (quantity_order[i] != oldname)
        {
            new_quantity_order.push_back(quantity_order[i]);
        }
        else
            out = true;
    }
    quantity_order = new_quantity_order;
    return out;
}

vector<string> QuanSet::AllConstituents()
{
    if (parent)
        return parent->AllConstituents();
    else
        return vector<string>();
}

vector<string> QuanSet::AllReactionParameters()
{
    if (parent)
        return parent->AllReactionParameters();
    else
        return vector<string>();

}

vector<string> QuanSet::ReviseQuanityOrder(const vector<string> &quantity, const string &constituent)
{
    vector<string> out = quantity_order;
    for (unsigned int j=0; j<quantity.size(); j++)
        for (unsigned int i=0; i<quantity_order.size(); i++)
        {
            if (quantity_order[i] == quantity[j])
                out[i] = constituent + ":" + quantity[j];
        }
    quantity_order = out;
    return out;
}

bool QuanSet::RenameQuantity(const string &oldname, const string &newname)
{
    bool out = false;
    for (unordered_map<string,Quan>::iterator it=begin(); it!=end(); it++)
        if (it->second.RenameQuantity(oldname, newname))
            out = true;
    return true;
}

void QuanSet::SetQuanPointers()
{
    if (parent!=nullptr)
    {
        for (unordered_map<string,Quan>::iterator it=begin(); it!=end(); it++)
            it->second.SetQuanPointers(parent);
    }
}
bool QuanSet::InitializePrecalcFunctions()
{
    bool out = true;

    for (unordered_map<string,Quan>::iterator it=begin(); it!=end(); it++)
        if (it->second.PreCalcFunction()->IndependentVariable()!="")
        {
            //qDebug()<<QString::fromStdString(it->first);
            out &= it->second.InitializePreCalcFunction();
        }

    return out;

}

bool QuanSet::RenameConstituentPrefix(const string &oldname, const string &newname)
{
    bool out = false;
    for (unordered_map<string,Quan>::iterator it=begin(); it!=end(); it++)
        if (it->second.RenameConstituentPrefix(oldname, newname))
            out = true;
    return out;
}

bool QuanSet::RenameConstituents(const string &oldname, const string &newname)
{
    vector<string> oldfullname;
    vector<string> newfullname;
    for (unordered_map<string, Quan>::iterator it = begin(); it != end(); it++)
    {
        if (aquiutils::split(it->first,':').size()==2)
        {   if (aquiutils::split(it->first,':')[0]==oldname)
            {
                oldfullname.push_back(it->first);
                newfullname.push_back(newname + ":" + aquiutils::split(it->first,':')[1]);
            }
        }
    }

    bool succeed = true;
    for (unsigned int i=0; i<oldfullname.size(); i++)
    {
        succeed &= RenameProperty(oldfullname[i],newfullname[i]);
        if (count(newfullname[i])>0)
        {   at(newfullname[i]).Description() = newname + ":" + aquiutils::split(newfullname[i],':')[1];
            at(newfullname[i]).Description(true) = newname + ":" + aquiutils::split(newfullname[i],':')[1];
        }
    }

    return succeed;
}

void QuanSet::CreateCPPcode(const string &source, const string header)
{
    ofstream sourcefile(source);
    ofstream headerfile(header);

    headerfile<<"class "<<this->Name()<<"\n";
    headerfile<<"{\n";
    headerfile<<"public:"<<"\n";
    headerfile<<"\t"<<this->Name()<<"();\n";
    headerfile<<"\tvirtual ~"<<this->Name()<<"();\n";
    headerfile<<"\t"<<this->Name()<<"(const "<<this->Name()<<"& other);\n";
    for (map<string,Quan>::iterator it=begin(); it!=end(); it++)
    {
        if (it->second.GetType()==Quan::_type::expression)
        {
            headerfile<<"\tdouble "<<it->first<<"() const;\n";
            sourcefile<<"double "<<this->name<<"::"<<it->first<<"() const;\n";
            sourcefile<<"{\n";

            sourcefile<<"}\n";
        }
    }
    for (map<string,Quan>::iterator it=begin(); it!=end(); it++)
    {
        if (it->second.GetType()==Quan::_type::value)
        {
            headerfile<<"\tdouble "<<it->first<<";\n";
        }
    }
    headerfile<<"}\n";
    headerfile.close();
    sourcefile.close();
}

QJsonObject QuanSet::toJson(bool allvariables, bool calculatevalue)
{
    QJsonObject out;
    for (map<string, Quan>::iterator it = begin(); it != end(); it++)
    {
        if (!it->second.AskFromUser() && !allvariables)
            continue;

        const string &delegate = it->second.Delegate();

        // expressionEditor: user-defined expression text (e.g. Observation.expression,
        // Objective_Function.expression). Always persist the source text — its
        // current numeric value is meaningless to round-trip.
        if (delegate == "expressionEditor")
        {
            out[QString::fromStdString(it->first)] =
                QString::fromStdString(at(it->first).GetProperty(false));
            continue;
        }

        // ValueBox / UnitBox: scalar UI fields — always persist the current
        // numeric value (matching Quan::toCommand).
        // Everything else: respect calculatevalue.
        const bool numeric =
            (delegate == "ValueBox" || delegate == "UnitBox" || calculatevalue);

        string value = at(it->first).GetProperty(numeric);

        // Storage is a mass-balance state variable. On an element that empties
        // rapidly the Newton solve can overshoot a little past zero, leaving a
        // small negative storage (observed ~1e-3 m^3 on a pond whose full volume
        // is ~50 m^3). That value is unphysical, and on reload it fails the
        // template criterion (e.g. Pond: "Storage>-0.0000001"), which aborts the
        // whole calibration cycle. Persist it as exactly zero: the state written
        // to disk is then always physically admissible, and the mass adjustment
        // is the size of the solver overshoot itself.
        if (it->first == "Storage")
        {
            try
            {
                if (std::stod(value) < 0.0) value = "0";
            }
            catch (...) { /* not numeric (expression text) -- leave unchanged */ }
        }

        out[QString::fromStdString(it->first)] =
            QString::fromStdString(value);
    }
    return out;
}

QJsonArray QuanSet::toJsonSetAsParameter()
{
    QJsonArray array;
    for (unordered_map<string,Quan>::iterator it=begin(); it!=end(); it++)
    {
        if (it->second.AskFromUser())
        {
            if (it->second.GetParameterAssignedTo()!="")
            {
                QJsonObject item;
                item["Object"] = QString::fromStdString(at("name").GetProperty());
                item["Parameter"] = QString::fromStdString(it->second.GetParameterAssignedTo());
                item["Quantity"] = QString::fromStdString(it->second.GetName());
                array.append(item);
            }
        }
    }
    return array;
}

#ifdef Q_JSON_SUPPORT
#include <QJsonObject>
#include <QJsonArray>

QJsonObject QuanSet::toJsonObjectFull() const
{
    QJsonObject json;

    // Identity
    json["name"] = QString::fromStdString(name);
    json["ObjectType"] = QString::fromStdString(ObjectType);
    json["description"] = QString::fromStdString(description);
    json["iconfilename"] = QString::fromStdString(iconfilename);
    json["typecategory"] = QString::fromStdString(typecategory);
    json["normalizing_quantity"] = QString::fromStdString(normalizing_quantity);

    // Quantity order
    QJsonArray order_arr;
    for (const auto& s : quantity_order)
        order_arr.append(QString::fromStdString(s));
    json["quantity_order"] = order_arr;

    // All Quan variables
    QJsonObject vars;
    for (auto it = cbegin(); it != cend(); ++it)
        vars[QString::fromStdString(it->first)] = it->second.toJsonObject();
    json["variables"] = vars;

    return json;
}
#endif
