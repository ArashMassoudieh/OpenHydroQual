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


#ifndef BLOCK_H
#define BLOCK_H
#include <map>
#include <string>
#include "Expression.h"
#include "Quan.h"
#include "Object.h"
#include "safevector.h"

using namespace std;

class System;
class Link;
class Reaction;

class Block: public Object
{
    public:
        Block();
        Block(System *parent);
        Block(const Block& other);
        Block& operator=(const Block& rhs);
        virtual ~Block();
        void AppendLink(int i, const Expression::loc &loc);
        double GetInflowValue(const string &variable,const Expression::timing &t);
        double GetInflowValue(const string &variable, const string &constituent, const Expression::timing &tmg);
		void shiftlinkIds(int i);
        bool deletelinkstofrom(const string& linkname="_all"); //deletes a specific links from the list of links to and from the block
        SafeVector<Link*> GetLinksFrom();
        SafeVector<Link*> GetLinksTo();
        void ClearLinksToFrom() {
            links_from_ids.clear(); links_to_ids.clear();
        }
        bool isrigid(const string& variable) { return Variable(variable)->isrigid(); }
        vector<Quan*> GetAllConstituentProperties(const string &s);
        CVector GetAllConstituentVals(const string &s, Expression::timing t);
        CVector GetAllReactionRates(vector<Reaction> *rxns, Expression::timing t);
        CVector GetAllReactionRates(Expression::timing t);
        double GetAvgOverLinks(const string& variable,const Expression::timing &tmg);
        double GetSumOverLinks(const string& variable,const Expression::timing &tmg);
        double GetMaxOverLinks(const string& variable,const Expression::timing &tmg);   // "<q>.m": the largest q over the links connected to the block that carry q; 0 if none does   // "<q>.t": the total of q over the links connected to the block that carry q
        void SetAllowLimitedFlow(bool allow)
        {
            allow_limited_flow = allow;
        };
        bool AllowLimitedFlow() {return allow_limited_flow;}
    protected:

    private:
        SafeVector<int> links_from_ids;
        SafeVector<int> links_to_ids;
        vector<string> corresponding_inflow_var;
        bool corresponding_inflow_var_extracted = false;
        bool allow_limited_flow = true;
};

#endif // BLOCK_H
